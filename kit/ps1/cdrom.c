/* cdrom.c — ver cdrom.h. Referência: nocash psx-spx (CDROM Controller). */
#ifdef KIT_VIDEO640
#include "video640.h"
#endif
#include "cdrom.h"
#include "io.h"
#include "ram.h"
#include "som.h"     /* V47: música XA */
#include "jogo.h"    /* do projeto: JOGO_DISCO_NOMES, JOGO_DISCO_RESERVA */

#include <stdio.h>
#include <string.h>

/* ---------------- disco ---------------- */

#define SETOR      2352u
#define T1_SETORES PS2_CD_T1_SETORES                     /* faixa 1 (dados) */
#define T2_INICIO  (T1_SETORES + 150u)                     /* INDEX 01 da faixa 2 */
#define T3_INICIO  (T1_SETORES + PS2_CD_T2_SETORES + 150u) /* INDEX 01 da faixa 3 */
/*
 * 0.59.0: até onde o arquivo do disco é lido. Os tamanhos acima são do disco do Tekken 3; num disco maior (mais de
 * 603 MB) tudo depois do setor 268934 era lido como zeros, sem erro. Agora vale o tamanho do arquivo quando ele passa
 * disso, e aí a tabela de faixas do Tekken não serve: uma faixa só, acabando no fim do arquivo. Disco menor: como antes.
 */
static uint32_t fim_dados = T1_SETORES;
#define DISCO_MAIOR (fim_dados > T1_SETORES)
#define LEADOUT    (DISCO_MAIOR ? fim_dados : T1_SETORES + PS2_CD_T2_SETORES + PS2_CD_T3_SETORES)

static FILE *disco;

/*
 * Acesso ao arquivo .bin. No PS2 real (fileXio carregado) a leitura é
 * ASSÍNCRONA: enquanto o jogo consome um bloco de 32 setores, o IOP já lê o
 * próximo para o outro buffer. Antes cada fread de 75 KB parava o EE ~150 ms
 * (USB 1.1) e o CD ocupava ~41% do tempo na luta. Fora do console (testes no
 * PC, PCSX2 via host:) usa stdio síncrono com a mesma lógica de blocos.
 */
#ifdef _EE
/* o SDK proíbe incluir fileXio_rpc.h junto com a newlib: declarações à mão.
 * Este descritor é só do cdrom (o resto do programa usa a libc normalmente). */
extern int  open(const char *path, int flags, ...);   /* <fcntl.h> colide com 'stat' */
extern int  ps2sdk_get_iop_fd(int fd);
extern int  close(int fd);
extern int  fileXioRead(int fd, void *buf, int size);
extern int  fileXioLseek(int fd, int offset, int whence);
extern void fileXioSetBlockMode(int blocking);
extern int  fileXioWaitAsync(int mode, int *retVal);
#define FXIO_WAIT     0
#define FXIO_NOWAIT   1
#define FXIO_COMPLETE 1
#include "kit/armazenamento.h"
static int fx_fd = -1;
#endif

#define CACHE_SETORES 32u
#define BLOCO_BYTES   (CACHE_SETORES * SETOR)          /* 75264 = 64 * 1176 */
static uint8_t  blocos[2][BLOCO_BYTES] __attribute__((aligned(64)));
static unsigned atual;                                 /* buffer em uso */
static uint32_t cache_ini = 0xFFFFFFFFu, cache_n;      /* setores no buffer atual */
static int      pend;                                  /* leitura em andamento no outro buffer */
static volatile int pend_feita, pend_bytes;            /* resultado já colhido (0.55.0: a thread de leitura grava) */
static uint32_t pend_ini;
static uint32_t pos_arquivo = 0xFFFFFFFFu;             /* próximo setor do arquivo */

static int arq_aberto(void)
{
#ifdef _EE
    if (fx_fd >= 0) return 1;
#endif
    return disco != NULL;
}

static int arq_seek(uint32_t lba)
{
#ifdef _EE
    if (fx_fd >= 0)
        return fileXioLseek(fx_fd, (int)(lba * SETOR), SEEK_SET) == (int)(lba * SETOR);
#endif
    return fseek(disco, (long)lba * (long)SETOR, SEEK_SET) == 0;
}

#ifdef _EE
/*
 * 0.55.0: leitura sem parar o jogo (ps2_cdrom_sem_espera = 1, ligado pelo port). O fread do stdio e o
 * fileXioRead que espera param a thread que chamou até o IOP responder; aqui quem chama é uma thread só para
 * isso, um nível de prioridade acima da do jogo: dorme enquanto o IOP posiciona e lê, acorda só para guardar
 * o resultado, e o jogo segue. Vale para os dois caminhos do disco (fileXio no console, stdio pelo host: do
 * ps2link). Sem a opção nada disto é criado e a leitura é a de sempre.
 * Uma leitura por vez; enquanto ela está em voo (pend && !pend_feita) a thread do jogo não toca no arquivo.
 */
#include <kernel.h>
int ps2_cdrom_sem_espera;
static int      fio_thread = -1, fio_sema = -1;
static void    *fio_buf;
static int      fio_bytes;
static long     fio_pos = -1;           /* >= 0: posicionar antes de ler */
static int      pend_thread;            /* a leitura pendente foi entregue à thread (não ao fileXio sem espera) */
static uint8_t  fio_pilha[16 * 1024] __attribute__((aligned(16)));
extern void *_gp;
static void fio_corpo(void *arg)
{
    (void)arg;
    for (;;) {
        int n = 0;
        WaitSema(fio_sema);
        if (fx_fd >= 0) {
            if (fio_pos < 0 || fileXioLseek(fx_fd, (int)fio_pos, SEEK_SET) == (int)fio_pos)
                n = fileXioRead(fx_fd, fio_buf, fio_bytes);
            if (n < 0) n = 0;
        } else if (fio_pos < 0 || fseek(disco, fio_pos, SEEK_SET) == 0)
            n = (int)fread(fio_buf, 1, (size_t)fio_bytes, disco);
        fio_pos = -1;
        pend_bytes = n;
        pend_feita = 1;
    }
}
/* 1 = a thread de leitura existe (criada na primeira vez) */
static int fio_pronta(void)
{
    ee_sema_t sm;
    ee_thread_t t;
    if (fio_thread >= 0) return 1;
    if (!ps2_cdrom_sem_espera || (fx_fd < 0 && !disco) || fio_thread == -2) return 0;
    memset(&sm, 0, sizeof sm); sm.init_count = 0; sm.max_count = 1;
    fio_sema = CreateSema(&sm);
    if (fio_sema < 0) { fio_thread = -2; return 0; }
    memset(&t, 0, sizeof t);
    t.func = (void *)fio_corpo; t.stack = fio_pilha; t.stack_size = sizeof fio_pilha;
    t.gp_reg = &_gp;
    {   /* a thread de leitura tem de ganhar da do jogo (que nunca dorme): um nível acima dela. Se o jogo
         * já está no nível mais alto, ele desce um. */
        ee_thread_status_t st;
        int eu = GetThreadId(), p = 1;
        memset(&st, 0, sizeof st);
        if (ReferThreadStatus(eu, &st) >= 0) p = st.current_priority;
        if (p < 1) { p = 1; ChangeThreadPriority(eu, p); }
        t.initial_priority = p - 1;
        printf("cdrom: leitura em thread propria (%s, jogo na prioridade %d, leitura na %d)\n",
               fx_fd >= 0 ? "fileXio" : "stdio", p, p - 1);
    }
    fio_thread = CreateThread(&t);
    if (fio_thread < 0 || StartThread(fio_thread, NULL) < 0) {
        if (fio_thread >= 0) DeleteThread(fio_thread);
        DeleteSema(fio_sema);
        fio_thread = -2;                /* não tenta de novo: segue lendo na thread do jogo */
        return 0;
    }
    return 1;
}
#else
int ps2_cdrom_sem_espera;
#endif

/* começa a ler 'bytes' para buf (no stdio já termina aqui) */
static int pend_pedido;                 /* bytes pedidos na leitura pendente */
static void arq_iniciar(void *buf, int bytes)
{
    pend = 1; pend_feita = 0; pend_pedido = bytes;
#ifdef _EE
    pend_thread = 0;
    if (fio_pronta()) {                 /* 0.55.0: a thread de leitura posiciona (se fio_pos >= 0) e lê */
        pend_thread = 1;
        fio_buf = buf; fio_bytes = bytes;
        SignalSema(fio_sema);
        return;
    }
    if (fx_fd >= 0) {
        int r;
        fileXioSetBlockMode(FXIO_NOWAIT);
        r = fileXioRead(fx_fd, buf, bytes);
        fileXioSetBlockMode(FXIO_WAIT);
        /* V61 (revisão da equipe): o pedido nem saiu: sem isto o
         * fileXioWaitAsync devolvia o resultado da operação anterior */
        if (r < 0) { pend_bytes = 0; pend_feita = 1; }
        return;
    }
#endif
    pend_bytes = (int)fread(buf, 1, (size_t)bytes, disco);
    pend_feita = 1;
}

/* resultado da leitura pendente; bloqueia se 'esperar' */
static int arq_colher(int esperar)
{
    if (pend_feita) return 1;
#ifdef _EE
    if (pend_thread) {                  /* 0.55.0: em voo na thread (ela ganha o EE assim que o IOP responder) */
        if (!esperar) return 0;
        while (!pend_feita) nopdelay();
        return 1;
    }
    if (fx_fd >= 0) {
        int r = 0, c;
        fileXioSetBlockMode(FXIO_NOWAIT);
        if (esperar) { fileXioWaitAsync(FXIO_WAIT, &r); c = FXIO_COMPLETE; }
        else c = fileXioWaitAsync(FXIO_NOWAIT, &r);
        fileXioSetBlockMode(FXIO_WAIT);
        if (c != FXIO_COMPLETE) return 0;
        pend_bytes = r < 0 ? 0 : r;
        pend_feita = 1;
        return 1;
    }
#endif
    (void)esperar;
    return 1;
}

/* 1 se não há leitura do CD em andamento no fileXio (sem esperar): o CD-DA
 * (som.c) lê a faixa 2 só nesses momentos (o fileXio faz um pedido por vez). */
int ps2_cdrom_io_livre(void)
{
    return !pend || pend_feita || arq_colher(0);
}

static void antecipar(void)
{
    uint32_t prox = cache_ini + cache_n;
    uint32_t n;
    if (pend || cache_n != CACHE_SETORES || prox >= fim_dados || pos_arquivo != prox) return;
    n = fim_dados - prox;
    if (n > CACHE_SETORES) n = CACHE_SETORES;
    pend_ini = prox;
    pos_arquivo = prox + n;
    arq_iniciar(blocos[atual ^ 1u], (int)(n * SETOR));
}

static void cache_invalidar(void)
{
    if (pend) { arq_colher(1); pend = 0; }
    cache_n = 0; cache_ini = 0xFFFFFFFFu; pos_arquivo = 0xFFFFFFFFu;
}

/* tamanho do arquivo do disco, em setores (0 = não deu para saber) */
static uint32_t arq_setores(void)
{
    long n = -1;
#ifdef _EE
    if (fx_fd >= 0) n = fileXioLseek(fx_fd, 0, SEEK_END);
    else
#endif
    if (disco && fseek(disco, 0, SEEK_END) == 0) n = ftell(disco);
    return n > 0 ? (uint32_t)n / SETOR : 0u;
}

int ps2_cdrom_abrir(const char *pasta)
{
    static const char *nomes[] = { JOGO_DISCO_NOMES };   /* jogo.h */
    char caminho[300];
    unsigned i;

    for (i = 0; i < 2u * (sizeof(nomes) / sizeof(nomes[0])) && !arq_aberto(); i++) {
        /* 0.13.0: cada nome, e com ";1" se a pasta for o disco (ISO do criador) */
        if (!ps2_cdrom_caminho(caminho, sizeof(caminho), pasta, nomes[i / 2u], (int)(i & 1u))) continue;
#ifdef _EE
        if (kit_arm_filexio_ativo()) {
            {   /* abre pela libc e usa o descritor do IOP por baixo */
                int fd = open(caminho, 0 /* O_RDONLY */);
                fx_fd = fd >= 0 ? ps2sdk_get_iop_fd(fd) : -1;
                if (fd >= 0 && fx_fd < 0) close(fd);     /* não vaza o descritor */
            }
            if (fx_fd < 0) fx_fd = -1;
            else { break; }
            continue;
        }
#endif
        disco = fopen(caminho, "rb");
    }
    {
        const char *achou = arq_aberto() ? pasta : NULL;   /* pasta que abriu o disco */
#ifdef JOGO_DISCO_RESERVA
        if (!arq_aberto()) {
            disco = fopen(JOGO_DISCO_RESERVA, "rb");
            if (disco) { achou = JOGO_DISCO_RESERVA_PASTA; }
        }
#endif
        /* V59: a faixa de áudio abre agora, com o fileXio sem pedido em andamento */
        if (arq_aberto()) ps2_som_cdda_abrir(achou);
    }
    cache_invalidar();                       /* também esquece a posição do arquivo (arq_setores foi ao fim) */
    fim_dados = arq_setores();
    if (fim_dados < T1_SETORES) fim_dados = T1_SETORES;
    return arq_aberto();
}

/*
 * 0.55.0: leitura sem parar o jogo (ps2_cdrom_sem_espera). Na leitura fora da sequência (o jogo mudou de lugar
 * no disco) o ler_setor pede o bloco de 32 setores e ESPERA: no USB 1.1 são uns 100 ms com o jogo parado, a
 * cada pedaço de fase ou de fala que o jogo busca. Aqui o pedido vai para a thread de leitura e, enquanto os
 * dados não chegam, o setor simplesmente ainda não está pronto: o drive do jogo "demora a achar o lugar", como
 * um drive de verdade, e o jogo continua rodando.
 * 1 = ler_setor(lba) não vai esperar o disco; 0 = leitura a caminho, perguntar de novo depois.
 */
static int ler_pronto(uint32_t lba)
{
    uint32_t n;
    if (!arq_aberto() || lba >= fim_dados) return 1;
    if (lba - cache_ini < cache_n) return 1;                /* está no buffer atual */
    if (pend) {
        if (!arq_colher(0)) return 0;                       /* leitura em voo (o fileXio faz uma por vez) */
        if (lba - pend_ini < CACHE_SETORES) return 1;       /* é o bloco pedido: ler_setor só troca de buffer */
        pend = 0;                                           /* antecipação de outro lugar: descartada */
        if (pend_bytes != pend_pedido) pos_arquivo = 0xFFFFFFFFu;
    }
    n = fim_dados - lba;
    if (n > CACHE_SETORES) n = CACHE_SETORES;
    if (pos_arquivo != lba) {
#ifdef _EE
        if (fio_pronta()) fio_pos = (long)lba * (long)SETOR;   /* a thread posiciona e lê */
        else
#endif
        if (!arq_seek(lba)) return 1;                       /* erro de posição: o ler_setor trata */
    }
    pend_ini = lba;
    pos_arquivo = lba + n;
    arq_iniciar(blocos[atual ^ 1u], (int)(n * SETOR));
    return arq_colher(0);                                   /* no PC (stdio) a leitura já terminou */
}

static int ler_setor(uint32_t lba, uint8_t *buf)
{
    if (!arq_aberto() || lba >= fim_dados) {   /* áudio/além do fim: zeros */
        memset(buf, 0, SETOR);
        return 0;
    }
    if (lba - cache_ini >= cache_n) {
        if (pend && lba - pend_ini < CACHE_SETORES) {
            /* próximo bloco já pedido: usa (só espera se ainda não chegou) */
            arq_colher(1);
            pend = 0;
            atual ^= 1u;
            cache_ini = pend_ini;
            cache_n = (uint32_t)pend_bytes / SETOR;
            if (cache_n < CACHE_SETORES) pos_arquivo = 0xFFFFFFFFu;
        } else {
            /* fora da sequência: descarta a antecipação e lê agora */
            uint32_t n = fim_dados - lba;
            if (pend) {
                arq_colher(1); pend = 0;
                /* V61: leitura descartada curta ou com erro: a posição do
                 * arquivo não é a que antecipar() supôs */
                if (pend_bytes != pend_pedido) pos_arquivo = 0xFFFFFFFFu;
            }
            if (n > CACHE_SETORES) n = CACHE_SETORES;
            if (pos_arquivo != lba && !arq_seek(lba)) {
                cache_n = 0; pos_arquivo = 0xFFFFFFFFu;
                memset(buf, 0, SETOR);
                return 0;
            }
            arq_iniciar(blocos[atual], (int)(n * SETOR));
            arq_colher(1);
            pend = 0;
            cache_ini = lba;
            cache_n = (uint32_t)pend_bytes / SETOR;
            pos_arquivo = lba + cache_n;
            if (cache_n < n) pos_arquivo = 0xFFFFFFFFu;
        }
        if (lba - cache_ini >= cache_n) {
            cache_n = 0; pos_arquivo = 0xFFFFFFFFu;
            memset(buf, 0, SETOR);
            return 0;
        }
    }
    memcpy(buf, blocos[atual] + (size_t)(lba - cache_ini) * SETOR, SETOR);
    antecipar();
    return 1;
}

/* 2048 bytes de dados de um setor (modo 1 ou modo 2 forma 1). */
int ps2_cdrom_ler_dados(uint32_t lba, uint8_t *dst)
{
    static uint8_t buf[SETOR];
    if (!ler_setor(lba, buf)) return 0;
    memcpy(dst, buf + (buf[15] == 1u ? 16u : 24u), 2048u);
    return 1;
}

/* ---------------- utilidades ---------------- */

static uint8_t bcd2bin(uint8_t b) { return (uint8_t)((b >> 4) * 10u + (b & 15u)); }
static uint8_t bin2bcd(uint32_t v) { return (uint8_t)(((v / 10u) << 4) | (v % 10u)); }

/* LBA (0 = 00:02:00) -> MSF em BCD */
static void lba_para_msf(uint32_t lba, uint8_t *m, uint8_t *s, uint8_t *f)
{
    uint32_t t = lba + 150u;
    *m = bin2bcd(t / 4500u);
    *s = bin2bcd((t / 75u) % 60u);
    *f = bin2bcd(t % 75u);
}

/* ---------------- estado do controlador ---------------- */

#define STAT_MOTOR  0x02u
#define STAT_READ   0x20u
#define STAT_SEEK   0x40u
#define STAT_PLAY   0x80u

#define INT1 1u   /* dados prontos */
#define INT2 2u   /* comando concluído (2ª resposta) */
#define INT3 3u   /* 1ª resposta */
#define INT4 4u   /* DataEnd (fim da faixa de áudio) */
#define INT5 5u   /* erro */
#define MODO_AUTOPAUSE 0x02u

#define CICLOS_1A_RESP   50000u
#define CICLOS_SETOR_1X  451584u   /* 33.868.800 / 75 */

typedef struct {
    uint32_t quando;
    uint8_t  tipo, n, busca;            /* busca = 1: a 2ª resposta (INT2) de um SeekL/SeekP */
    uint8_t  resp[16];
} Evento;

static Evento   fila[8];
static unsigned n_fila;

static uint8_t  indice, ie, iflag;
static uint8_t  param[16], n_param;
static uint8_t  resp[16], n_resp, pos_resp;
static uint8_t  stat = STAT_MOTOR, modo;
static uint8_t  filtro[2];                  /* Setfilter: arquivo e canal (Getparam devolve) */
static uint32_t alvo_lba, atual_lba;
static int      setloc_pendente, lendo, ocupado;
static uint32_t prox_setor;
static uint8_t  setor[SETOR], setor_ok;     /* último setor lido */
static uint32_t setor_lba;                  /* LBA do último setor lido */
static int      setor_pedido;               /* jogo já pediu os dados (BFRD)? */
/* BFRD escrito quando ainda não havia setor de dados: fica pendente e é
 * atendido quando o próximo setor de dados chegar (antes ficava sem DRQ para
 * sempre: o libcd não escreve BFRD de novo). Limpo por BFRD=0, nova leitura
 * e reset. */
static int      bfrd_pendente;
/* 0.59.0: BFRD deixado em 1 desde antes da leitura: no console o setor que chega já aparece no FIFO, sem outro pedido
 * (ler o setor inteiro desliga o BFRD). O setor vai para o FIFO, mas só conta como pedido (e solta o próximo do disco)
 * quando o jogo ler o 1º byte: quem escreve BFRD de novo a cada setor (a libcd) continua no mesmo ritmo de antes. */
static int      bfrd_ligado, fifo_adiantado;
static void preparar_fifo(void);
static void encher_fifo(void);
static uint32_t setor_quando;               /* quando o último setor foi lido */
static uint32_t ultima_leitura;             /* V48: última leitura física (dado ou XA) */
static uint8_t  fifo[SETOR];
static uint32_t fifo_n, fifo_pos;
static uint32_t agora;                      /* ciclos PS1 (última atualização) */

void ps2_cdrom_reset(void)
{
    cache_invalidar();
    n_fila = 0; indice = iflag = 0;
    /* A BIOS do PS1 termina o boot com as interrupções do CD habilitadas
     * (IE = 1Fh) e o libcd do Tekken não as reabilita: com IE = 0 a resposta
     * do 1º comando nunca virava IRQ e o boot esperava ~12 s pelo timeout
     * "CD_cw:(CdlNop)" (achado na análise do log pelo ChatGPT). */
    ie = 0x1Fu;
    n_param = n_resp = pos_resp = 0;
    stat = STAT_MOTOR; modo = 0; filtro[0] = filtro[1] = 0;
    alvo_lba = atual_lba = 0;
    setloc_pendente = lendo = ocupado = 0;
    fifo_n = fifo_pos = 0; setor_ok = 0; setor_pedido = 0; bfrd_pendente = 0; bfrd_ligado = fifo_adiantado = 0;
    ultima_leitura = agora - CICLOS_SETOR_1X;   /* a 1ª leitura não espera */
}

static void agendar(uint32_t atraso, uint8_t tipo, const uint8_t *r, uint8_t n)
{
    Evento *e;
    if (n_fila >= 8) return;
    e = &fila[n_fila++];
    /* 0.59.0: comando dado durante uma busca: a resposta dele chega antes do fim da busca. Antes a fila era só por
     * ordem de chegada e o jogo recebia o INT2 da busca no lugar do INT3 que esperava. */
    if (tipo == INT3 && n_fila > 1u && e[-1].busca && (int32_t)(e[-1].quando - (agora + atraso)) > 0) {
        *e = e[-1]; e--;
    }
    e->busca = 0;
    e->quando = agora + atraso;
    e->tipo = tipo;
    e->n = n;
    memcpy(e->resp, r, n);
}

static void agendar_stat(uint32_t atraso, uint8_t tipo)
{
    agendar(atraso, tipo, &stat, 1);
}

/* V59: ver cdrom.h. Como o controlador do PS1: o motor para de tocar e, no
 * fim normal com Autopause, vem DataEnd. */
void ps2_cdrom_cdda_fim(int normal)
{
    if (stat & STAT_PLAY) atual_lba = ps2_som_cdda_lba();
    stat &= (uint8_t)~STAT_PLAY;
    if (normal && (modo & MODO_AUTOPAUSE)) agendar_stat(CICLOS_1A_RESP, INT4);
}

static void remover_int1(void)
{
    unsigned i, j = 0;
    for (i = 0; i < n_fila; i++)
        if (fila[i].tipo != INT1) fila[j++] = fila[i];
    n_fila = j;
}

/* 0.59.0: leitura mandada no meio de uma busca (Destruction Derby Raw): no console a busca não avisa mais que acabou.
 * Vale igual para Play, Stop, Pause, Init e outra busca: senão o jogo receberia o INT2 da busca no lugar do deles. */
static void remover_busca(void)
{
    unsigned i, j = 0;
    for (i = 0; i < n_fila; i++)
        if (!fila[i].busca) fila[j++] = fila[i];
    n_fila = j;
}

static uint32_t periodo_setor(void)
{
    return (modo & 0x80u) ? CICLOS_SETOR_1X / 2u : CICLOS_SETOR_1X;
}

static void comecar_leitura(void)
{
    remover_busca();
    /* 0.59.0: o mesmo Setloc + ReadN repetido antes do 1º setor: a leitura em andamento continua (antes cada repetição
     * adiava o setor, e um jogo que repete até ver o dado nunca o via) */
    if (lendo && !setor_ok && setloc_pendente && alvo_lba == atual_lba) { setloc_pendente = 0; return; }
    setor_ok = 0;            /* nova leitura: não espera pelo setor antigo */
    setor_pedido = 0;
    bfrd_pendente = 0;
    if (fifo_adiantado) fifo_adiantado = 0, fifo_n = fifo_pos = 0;   /* setor antigo que o jogo nem começou a ler */
    remover_int1();          /* INT1 da leitura anterior não vale para a nova */
    if (setloc_pendente) { atual_lba = alvo_lba; setloc_pendente = 0; }
    lendo = 1;
    stat = (uint8_t)((stat | STAT_READ | STAT_MOTOR) & ~(STAT_PLAY | STAT_SEEK));   /* 0.59.0: depois de um Stop o motor volta a girar */
    prox_setor = agora + periodo_setor() + CICLOS_1A_RESP;
    if (ps2_cdrom_sem_espera) (void)ler_pronto(atual_lba);   /* 0.55.0: o pedido ao disco já sai agora */
}

volatile uint32_t ps2_cd_n_cmd;   /* 0.32.0: comandos do jogo ao CD (ver cdrom.h) */
static void comando(uint8_t cmd)
{
    if (cmd != 0x01u) ps2_cd_n_cmd++;
    uint8_t r[8];
    uint32_t t;

    ocupado = 1;
    switch (cmd) {
    case 0x01:                                    /* GetStat (Nop) */
        agendar_stat(CICLOS_1A_RESP, INT3);
        break;
    case 0x02:                                    /* Setloc mm ss ff */
        t = bcd2bin(param[0]) * 4500u + bcd2bin(param[1]) * 75u + bcd2bin(param[2]);
        alvo_lba = t >= 150u ? t - 150u : 0u;
        setloc_pendente = 1;
        agendar_stat(CICLOS_1A_RESP, INT3);
        break;
    case 0x03:                                    /* Play (CDDA): som.c toca a faixa (V59) */
        if (setloc_pendente) { atual_lba = alvo_lba; setloc_pendente = 0; }
        if (n_param >= 1u && param[0]) {          /* Play com a faixa (BCD): começo dela */
            uint8_t f = bcd2bin(param[0]);
            atual_lba = DISCO_MAIOR ? 0u : f == 2u ? T2_INICIO : f == 3u ? T3_INICIO : 0u;
        }
        lendo = 0; remover_int1(); remover_busca();
        stat = (uint8_t)((stat | STAT_PLAY | STAT_MOTOR) & ~STAT_READ);
        agendar_stat(CICLOS_1A_RESP, INT3);
        /* depois da resposta: se não há o que tocar, som.c avisa o fim já
         * (ps2_cdrom_cdda_fim tira o STAT_PLAY; o INT4 vem depois do INT3) */
        ps2_som_cd_cmd(cmd, param, atual_lba);
        break;
    case 0x06: case 0x1B:                         /* ReadN / ReadS */
        ps2_som_cd_cmd(cmd, param, 0);            /* V59: para o CD-DA */
        agendar_stat(CICLOS_1A_RESP, INT3);
        comecar_leitura();
        break;
    case 0x07:                                    /* MotorOn */
        stat |= STAT_MOTOR;
        agendar_stat(CICLOS_1A_RESP, INT3);
        agendar_stat(CICLOS_1A_RESP * 4u, INT2);
        break;
    case 0x08:                                    /* Stop */
        if (stat & STAT_PLAY) atual_lba = ps2_som_cdda_lba();   /* V59: onde parou */
        ps2_som_cd_cmd(cmd, param, 0);            /* V59: para o CD-DA */
        lendo = 0; remover_int1(); remover_busca();
        agendar_stat(CICLOS_1A_RESP, INT3);
        stat = 0;
        agendar_stat(CICLOS_1A_RESP * 4u, INT2);
        break;
    case 0x09:                                    /* Pause */
        if (stat & STAT_PLAY) atual_lba = ps2_som_cdda_lba();   /* V59: Play retoma daqui */
        ps2_som_cd_cmd(cmd, param, 0);            /* V59: para o CD-DA */
        agendar_stat(CICLOS_1A_RESP, INT3);
        lendo = 0; remover_int1(); remover_busca();
        stat &= (uint8_t)~(STAT_READ | STAT_PLAY | STAT_SEEK);
        agendar_stat(CICLOS_1A_RESP + periodo_setor(), INT2);
        break;
    case 0x0A: case 0x1C:                         /* Init / Reset */
        lendo = 0; remover_int1(); remover_busca();
        modo = 0;
        ps2_som_cd_cmd(cmd, param, 0);
        stat = STAT_MOTOR;
        agendar_stat(CICLOS_1A_RESP, INT3);
        if (cmd == 0x0A) agendar_stat(CICLOS_1A_RESP * 8u, INT2);
        break;
    case 0x0B: case 0x0C: case 0x0D: case 0x12:   /* Mute/Demute/Setfilter/SetSession */
        if (cmd != 0x12) ps2_som_cd_cmd(cmd, param, 0);   /* V47: mudo e filtro do XA */
        if (cmd == 0x0D) { filtro[0] = param[0]; filtro[1] = param[1]; }
        agendar_stat(CICLOS_1A_RESP, INT3);
        if (cmd == 0x12) agendar_stat(CICLOS_1A_RESP * 4u, INT2);
        break;
    case 0x0E:                                    /* Setmode */
        modo = param[0];
        ps2_som_cd_cmd(cmd, param, 0);
        agendar_stat(CICLOS_1A_RESP, INT3);
        break;
    case 0x0F:                                    /* Getparam */
        r[0] = stat; r[1] = modo; r[2] = 0; r[3] = filtro[0]; r[4] = filtro[1];
        agendar(CICLOS_1A_RESP, INT3, r, 5);
        break;
    case 0x10:                                    /* GetlocL: cabeçalho do setor */
        agendar(CICLOS_1A_RESP, INT3, setor + 12, 8);
        break;
    case 0x11: {                                  /* GetlocP */
        uint32_t trilha = 1, ini = 0, rel, ind = 1;
        if (stat & STAT_PLAY) atual_lba = ps2_som_cdda_lba();   /* V59: onde o CD-DA está */
        /* faixa pelo INDEX 00 (o pregap de 2 s é da faixa seguinte); no
         * pregap, índice 0 e o tempo contando até o INDEX 01 */
        if (DISCO_MAIOR) { }                                    /* 0.59.0: uma faixa só */
        else if (atual_lba >= T3_INICIO - 150u) { trilha = 3; ini = T3_INICIO; }
        else if (atual_lba >= T2_INICIO - 150u) { trilha = 2; ini = T2_INICIO; }
        if (atual_lba < ini) { ind = 0; rel = ini - atual_lba; }
        else rel = atual_lba - ini;
        r[0] = bin2bcd(trilha); r[1] = (uint8_t)ind;
        r[2] = bin2bcd(rel / 4500u); r[3] = bin2bcd((rel / 75u) % 60u);
        r[4] = bin2bcd(rel % 75u);
        lba_para_msf(atual_lba, &r[5], &r[6], &r[7]);
        agendar(CICLOS_1A_RESP, INT3, r, 8);
        break; }
    case 0x13:                                    /* GetTN */
        r[0] = stat; r[1] = 0x01; r[2] = DISCO_MAIOR ? 0x01 : 0x03;
        agendar(CICLOS_1A_RESP, INT3, r, 3);
        break;
    case 0x14: {                                  /* GetTD trilha */
        uint32_t tr = bcd2bin(param[0]), lba;
        uint8_t m, s, f;
        lba = tr == 0 ? LEADOUT : (tr == 1 || DISCO_MAIOR) ? 0u : tr == 2 ? T2_INICIO : T3_INICIO;
        lba_para_msf(lba, &m, &s, &f);
        r[0] = stat; r[1] = m; r[2] = s;
        agendar(CICLOS_1A_RESP, INT3, r, 3);
        break; }
    case 0x15: case 0x16:                         /* SeekL / SeekP */
        ps2_som_cd_cmd(cmd, param, 0);            /* V59: para o CD-DA */
        if (setloc_pendente) { atual_lba = alvo_lba; setloc_pendente = 0; }
        lendo = 0; remover_int1(); remover_busca();
        stat = (uint8_t)((stat | STAT_SEEK | STAT_MOTOR) & ~(STAT_READ | STAT_PLAY));
        agendar_stat(CICLOS_1A_RESP, INT3);
        stat &= (uint8_t)~STAT_SEEK;
        if (n_fila < 8u) {
            agendar_stat(CICLOS_1A_RESP * 6u, INT2);
            fila[n_fila - 1u].busca = 1;
        }
        break;
    case 0x19:                                    /* Test */
        if (param[0] == 0x20) {
            r[0] = 0x94; r[1] = 0x09; r[2] = 0x19; r[3] = 0xC0;
            agendar(CICLOS_1A_RESP, INT3, r, 4);
        } else {
            agendar_stat(CICLOS_1A_RESP, INT3);
        }
        break;
    case 0x1A: {                                  /* GetID: disco licenciado NTSC-U */
        static const uint8_t id[8] = {0x02,0x00,0x20,0x00,'S','C','E','A'};
        agendar_stat(CICLOS_1A_RESP, INT3);
        agendar(CICLOS_1A_RESP * 2u, INT2, id, 8);
        break; }
    case 0x1E:                                    /* ReadTOC */
        agendar_stat(CICLOS_1A_RESP, INT3);
        agendar_stat(CICLOS_1A_RESP * 20u, INT2);
        break;
    default:
        r[0] = (uint8_t)(stat | 1u); r[1] = 0x40;
        agendar(CICLOS_1A_RESP, INT5, r, 2);
        break;
    }
    n_param = 0;
}

/* ---------------- tempo ---------------- */

void ps2_cdrom_update(uint32_t ciclos)
{
    agora = ciclos;

    /* leitura contínua: um setor a cada 1/75 s (ou 1/150 s em 2x) */
    if (lendo && (int32_t)(agora - prox_setor) >= 0) {
        int tem_int1 = 0;
        unsigned i;
        for (i = 0; i < n_fila; i++) if (fila[i].tipo == INT1) tem_int1 = 1;
        /* O port roda mais devagar que um PS1 em alguns trechos: o drive
         * espera o jogo reconhecer o setor anterior (INT1 entregue e com
         * ack) antes de ler o próximo, senão um setor se perderia. */
        /* Espera o jogo pedir os dados do setor anterior (o port pode ser
         * mais lento que um PS1), mas não para sempre: se o jogo ignorar um
         * setor (o hardware real simplesmente segue), após 8 períodos o
         * drive entrega o próximo. */
        /* V48: na recuperação de atraso, no máximo 2x a cadência entre duas
         * leituras quaisquer (um setor XA não muda setor_quando, e sem isto
         * o setor seguinte saía na mesma conferência) */
        if (!tem_int1 && iflag == 0 &&
            (uint32_t)(agora - ultima_leitura) >= periodo_setor() / 2u &&
            (!setor_ok ||
             (setor_pedido && (uint32_t)(agora - setor_quando) >= periodo_setor() / 2u) ||
             (!setor_pedido && (uint32_t)(agora - setor_quando) >= 8u * periodo_setor())) &&
            /* 0.55.0: sem parar o jogo, o setor só sai quando os dados já chegaram do disco */
            (!ps2_cdrom_sem_espera || ler_pronto(atual_lba))) {
            prox_setor += periodo_setor();
            /* V48: se o jogo demorou a atender (o drive esperou), recupera o
             * atraso: o próximo setor sai assim que o jogo pedir este (no
             * máximo 2x mais rápido, pela regra do meio período acima). Antes
             * o horário recomeçava do "agora" e cada demora era perdida de
             * vez: no vídeo da abertura o CD (vídeo e música juntos) andava
             * a ~92% do PS1 nos trechos pesados e o som falhava. Mais de 8
             * setores de atraso (pausa longa): recomeça do agora. */
            if ((int32_t)(agora - prox_setor) >= (int32_t)(8u * periodo_setor()))
                prox_setor = agora + periodo_setor();
            {
                static uint8_t novo[SETOR];
                if (!ler_setor(atual_lba, novo) && atual_lba < fim_dados) {
                    uint8_t r[2];
                    r[0] = (uint8_t)(stat | 1u); r[1] = 0x04;      /* erro de leitura */
                    lendo = 0;
                    agendar(0, INT5, r, 2);
                    return;
                }
                atual_lba++;
                ultima_leitura = agora;
                /* Setor de som XA = bits de áudio E de tempo real do submodo.
                 * 0.70.0 (K15), como o PS1: com o XA ligado toca; com o XA
                 * ligado ou o filtro ligado não chega ao jogo; sem o bit de
                 * tempo real é dado comum. O setor de som NÃO substitui o setor de dados pendente:
                 * no console o jogo é mais lento e pede os dados depois que o
                 * próximo setor (XA da música) já passou; antes o XA apagava
                 * o dado e o libcd esperava para sempre (luta travada). */
                const int som = (novo[18] & 0x44u) == 0x44u;
                if (som && (modo & 0x40u)) ps2_som_xa(novo);
                if (som && (modo & 0x48u)) {
                    if (!setor_ok) setor_quando = agora;
                } else {
                    uint8_t st = stat;
                    memcpy(setor, novo, SETOR);
#ifdef KIT_VIDEO640
                    video640_setor(novo);
#endif
                    setor_lba = atual_lba - 1u;
                    setor_pedido = 0;
                    setor_quando = agora;
                    setor_ok = 1;
                    agendar(0, INT1, &st, 1);
                    if (bfrd_pendente && fifo_pos >= fifo_n) {
                        bfrd_pendente = 0;
                        preparar_fifo();
                    } else if (bfrd_ligado && (fifo_pos >= fifo_n || fifo_adiantado)) {
                        encher_fifo();
                        fifo_adiantado = 1;
                    }
                }
            }
        }
    }

    /* entrega o próximo evento quando o anterior já foi reconhecido */
    if (n_fila && iflag == 0 && (int32_t)(agora - fila[0].quando) >= 0) {
        Evento e = fila[0];
        memmove(fila, fila + 1, (n_fila - 1u) * sizeof(Evento));
        n_fila--;
        memcpy(resp, e.resp, e.n);
        n_resp = e.n; pos_resp = 0;
        iflag = e.tipo;
        if (e.tipo == INT3) ocupado = 0;
        if (iflag & ie & 0x1Fu)
            ps2_irq_raise(IRQ_CDROM);
    }
}

/* ---------------- registradores ---------------- */

static uint8_t status_reg(void)
{
    uint8_t s = indice;
    if (n_param == 0) s |= 0x08;                 /* PRMEMPT */
    if (n_param < 16) s |= 0x10;                 /* PRMWRDY */
    if (pos_resp < n_resp) s |= 0x20;            /* RSLRRDY */
    if (fifo_pos < fifo_n) s |= 0x40;            /* DRQSTS */
    if (ocupado) s |= 0x80;                      /* BUSYSTS */
    return s;
}

/* o jogo começou a ler um setor que foi para o FIFO sem pedido (ver fifo_adiantado) */
static void fifo_em_uso(void)
{
    fifo_adiantado = 0;
    if (!setor_pedido) setor_quando = agora;
    setor_pedido = 1;
}

static uint32_t fifo_byte(void)
{
    uint32_t v;
    if (fifo_pos >= fifo_n) return 0;
    v = fifo[fifo_pos++];
    if (fifo_pos >= fifo_n) bfrd_ligado = 0;
    return v;
}

uint8_t ps2_cdrom_read(uint32_t reg)
{
    switch (reg & 3u) {
    case 0: return status_reg();
    case 1: return pos_resp < n_resp ? resp[pos_resp++] : 0;
    case 2: if (fifo_adiantado) fifo_em_uso();
            return (uint8_t)fifo_byte();
    case 3: return (indice & 1u) ? (uint8_t)(0xE0u | iflag) : (uint8_t)(0xE0u | ie);
    }
    return 0;
}

static void encher_fifo(void)
{
    if (modo & 0x20u) {                          /* setor inteiro (0x924) */
        memcpy(fifo, setor + 12, 0x924u); fifo_n = 0x924u;
    } else {                                     /* só dados (0x800, Mode2 Form1) */
        memcpy(fifo, setor + 24, 0x800u); fifo_n = 0x800u;
    }
    fifo_pos = 0;
}

static void preparar_fifo(void)
{
    fifo_adiantado = 0;
    if (!setor_pedido) setor_quando = agora;   /* conta a partir do pedido */
    setor_pedido = 1;
    if (!setor_ok) { fifo_n = fifo_pos = 0; bfrd_pendente = 1; return; }
    bfrd_pendente = 0;
    encher_fifo();
}

void ps2_cdrom_write(uint32_t reg, uint8_t v)
{
    reg &= 3u;
    if (reg == 0) { indice = v & 3u; return; }
    switch ((reg << 2) | indice) {
    case (1u << 2) | 0u: comando(v); break;                       /* comando */
    case (2u << 2) | 0u: if (n_param < 16) param[n_param++] = v; break;
    case (2u << 2) | 1u: {                                         /* IE */
        /* A linha de IRQ do CD é (IF & IE). Se já havia resposta pendente
         * quando o jogo habilita a interrupção, ela dispara agora (antes a
         * resposta do 1º comando, dada com IE=0, nunca virava IRQ e o boot
         * esperava ~12 s pelo timeout "CD_cw:(CdlNop)"). */
        uint8_t antes = iflag & ie & 0x1Fu;
        ie = v & 0x1Fu;
        if (!antes && (iflag & ie & 0x1Fu)) ps2_irq_raise(IRQ_CDROM);
        break;
    }
    case (3u << 2) | 0u:                                          /* pedido */
        bfrd_ligado = (v & 0x80u) != 0;
        if (v & 0x80u) { if (fifo_pos >= fifo_n || fifo_adiantado) preparar_fifo(); }
        else { fifo_adiantado = 0; fifo_n = fifo_pos = 0; bfrd_pendente = 0; }
        break;
    case (3u << 2) | 1u:                                          /* IF: ack */
        iflag &= (uint8_t)~(v & 0x1Fu);
        if (v & 0x40u) n_param = 0;
        /* 0.59.0: a resposta continua lá depois do ack, até a próxima chegar (medido no console pelos testes do
         * nugget): o jogo pode reconhecer a IRQ primeiro e ler a resposta depois. Antes ela sumia aqui e ele lia 0. */
        break;
    default: break;                                               /* volume etc. */
    }
}

void ps2_cdrom_dma(uint32_t madr, uint32_t palavras)
{
    uint32_t a = madr & 0x1FFFFCu, bytes = palavras * 4u, i;
    if (fifo_adiantado) fifo_em_uso();
    if (palavras <= (PS2_RAM_SIZE - a) / 4u) {       /* 0.70.0: em bloco (antes byte a byte); depois do fim do FIFO, zeros */
        uint32_t n = fifo_n - fifo_pos;
        if (n > bytes) n = bytes;
        memcpy(&g_ps1_ram[a], fifo + fifo_pos, n);
        memset(&g_ps1_ram[a + n], 0, bytes - n);
        if (bytes) ps2_cod_marcar_faixa(a, bytes);
        fifo_pos += n;
        if (n && fifo_pos >= fifo_n) bfrd_ligado = 0;
        return;
    }
    for (i = 0; i < palavras; i++) {
        uint32_t w = 0, k;
        for (k = 0; k < 4u; k++)
            w |= fifo_byte() << (8u * k);
        ps2_ram_set32(a, w);
        a = (a + 4u) & 0x1FFFFCu;
    }
}
