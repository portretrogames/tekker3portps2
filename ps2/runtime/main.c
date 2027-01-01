/*
 * main.c — ponto de entrada do port do Tekken 3 no PS2.
 *
 * 1. Prepara a memória do PS1 (RAM 2 MB + scratchpad).
 * 2. Carrega o executável do jogo (JOGO_EXE, formato PS-X EXE) na RAM
 *    (kit/ps1/exe.c). Procura o arquivo na mesma pasta do ELF (host: no
 *    PCSX2, mass: no PS2 real pelo USB), em host: e na pasta antiga, e
 *    depois dentro da imagem do disco (BOOT do SYSTEM.CNF).
 * 3. Inicia os registradores como a BIOS do PS1 faria (PC, GP, SP/FP).
 * 4. Entra no código recompilado pelo dispatch.
 *
 * Sem o disco ou sem o executável: tela "Jogo não encontrado" (V62, kit).
 * A execução para quando encontra código ou hardware não suportado.
 */
#include "telas.h"
#include "exe.h"
#include "kit/som.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <setjmp.h>

#include "cpu_state.h"
#include "memory.h"
#include "ram.h"
#include "quente.h"
#include "bios_hle.h"
#include "cdrom.h"
#include "interp.h"
#include "video_gs.h"
#include "jogo.h"
#include "kit/controle.h"
#include "kit/armazenamento.h"
#include "kit/diagnostico.h"

extern int psx_dispatch_game_compiled(CPUState *cpu, uint32_t addr);

/* Global: o CPUState é grande e não deve ficar na pilha do EE.
 * V56: é um apelido para dentro do bloco quente de ram.c (ram.h: lugar fixo
 * no cache de dados). */
extern CPUState g_ps2_cpu;
typedef char cpu_cabe_no_bloco[(PS2_CPU_NO_CACHE + sizeof(CPUState) <= PS2_COD_PAG_NO_CACHE) ? 1 : -1];

#define despachar(cpu, alvo) psx_dispatch_game_compiled((cpu), (alvo))

/* Monta "<pasta do ELF>" JOGO_EXE a partir de argv[0]. */
static int caminho_ao_lado_do_elf(const char *argv0, char *out, size_t tam)
{
    const char *fim = NULL;
    const char *p;
    size_t n;

    if (argv0 == NULL || argv0[0] == '\0')
        return 0;
    for (p = argv0; *p; p++)
        if (*p == '/' || *p == '\\' || *p == ':')
            fim = p;
    if (fim == NULL)
        return 0;
    n = (size_t)(fim - argv0) + 1u;
    if (n + sizeof(JOGO_EXE) > tam)
        return 0;
    memcpy(out, argv0, n);
    memcpy(out + n, JOGO_EXE, sizeof(JOGO_EXE));
    return 1;
}

int main(int argc, char **argv)
{
    static const char *alternativas[] = {
        "host:" JOGO_EXE,
        JOGO_PASTA_ANTIGA JOGO_EXE,
    };
    char caminho[256];
    char pasta_elf[200] = JOGO_PASTA_USB;
    Ps1Exe info;
    CPUState *cpu = &g_ps2_cpu;
    int ok = 0;
    unsigned i;


    /* PS2 real: reinicia o IOP e prepara o USB antes de tudo (kit) */
    {
        const int forcar = 0;
        static const char *const nomes[] = { JOGO_ARQUIVOS, NULL };
        const char *argv0 = argc > 0 ? argv[0] : NULL;
        int r;

        kit_arm_pasta_do_elf(argv0, pasta_elf, sizeof(pasta_elf));
        r = kit_arm_preparar(argv0, forcar);
        /* V62: rodando de dentro da ISO do criador (cdrom0:), o jogo está no disco: não espera o pendrive */
        if (r == KIT_ARM_OK && !(argv0 && strncmp(argv0, "cdrom", 5) == 0)) {
            /* o pendrive leva alguns segundos para montar */
            enum { N = sizeof(nomes) / sizeof(nomes[0]) - 1 };
            static char buf[2 * N][256];
            const char *caminhos[2 * N + 1];
            unsigned k;
            for (k = 0; k < N; k++) {
                snprintf(buf[2 * k], sizeof(buf[0]), "%s%s", pasta_elf, nomes[k]);
                snprintf(buf[2 * k + 1], sizeof(buf[0]), "%s%s", JOGO_PASTA_USB, nomes[k]);
                caminhos[2 * k] = buf[2 * k];
                caminhos[2 * k + 1] = buf[2 * k + 1];
            }
            caminhos[2 * N] = NULL;
            kit_arm_esperar(caminhos, 10000u, NULL, 0);
        }
        /* sem log: o que ainda sair pelo stdout (bibliotecas) é descartado;
         * pela rede cada linha esperava o PC */
        kit_log_silenciar();
        /* V47: som pelo audsrv (freesd + audsrv embutidos), 48 kHz estéreo */
        kit_som_iniciar(48000);
    }

    memset(cpu, 0, sizeof(*cpu));
    ps2_memory_init(cpu);               /* zera RAM e liga cpu->read/write */
    if (!ps2_video_init_telas()) return 1;   /* telas novas: só a tela (480i); o desenho do GS vem depois do AJUSTES */
    kit_controle_iniciar(2);            /* V59: portas 1 e 2; sem controle o jogo segue mesmo assim */
    { extern void ps2_cartao_iniciar(void); ps2_cartao_iniciar(); }   /* V59: memory card */

    /* Disco primeiro: procura a imagem na pasta do ELF (ver cdrom.c). */
    {
        char pasta[256] = "host:";
        if (argc > 0 && caminho_ao_lado_do_elf(argv[0], caminho, sizeof(caminho))) {
            size_t n = strlen(caminho) - (sizeof(JOGO_EXE) - 1u);
            if (n >= sizeof(pasta)) n = sizeof(pasta) - 1u;
            memcpy(pasta, caminho, n);
            pasta[n] = '\0';
        }
        /* V53: sem o disco ao lado do ELF (ex.: ELF de teste noutra pasta do
         * OPL), tenta a pasta padrão do jogo no pendrive */
        if (!ps2_cdrom_abrir(pasta) && !ps2_cdrom_abrir(JOGO_PASTA_USB)) {
            ps2_telas_erro_disco(pasta_elf, NULL);
            return 1;
        }
        jogo_tema_do_disco(pasta);      /* a arte do disco do jogador nas telas (tema_disco.c) */
    }
    ps2_telas_abertura();               /* a vinheta do kit, o título e o apoio com a arte do Tekken 3 */

    /* Executável: arquivo ao lado do ELF, alternativas, ou de dentro do disco */
    if (argc > 0 && caminho_ao_lado_do_elf(argv[0], caminho, sizeof(caminho)))
        ok = ps1_exe_carregar_arquivo(caminho, &info);
    for (i = 0; !ok && i < sizeof(alternativas) / sizeof(alternativas[0]); i++)
        ok = ps1_exe_carregar_arquivo(alternativas[i], &info);
    if (!ok) ok = ps1_exe_carregar_do_disco(JOGO_EXE, &info);
    if (!ok) {
        ps2_telas_erro_disco(pasta_elf, "A imagem abriu, mas o " JOGO_EXE " não.");
        return 1;
    }

    /* Tela AJUSTES (vídeo, tela, idioma, trapaças) e o modo de vídeo escolhido; depois o desenho do GS (VRAM
     * do PS1), e o modo não muda mais. */
    ps2_telas_ajustes(pasta_elf);
    if (!ps2_video_iniciar_desenho()) return 1;
    jogo_traducao_aplicar(ps2_telas_idioma());   /* traducao.c: nada sem tradução */

    /* Registradores iniciais, como a BIOS do PS1 deixa ao chamar o jogo. */
    ps1_exe_registradores(cpu, &info);


    /*
     * Laço de despacho (trampolim CPS). O código gerado não chama a próxima
     * função direto: cada função termina gravando o próximo endereço em
     * cpu->pc ("CPS jal" / "CPS: jr $ra") e retorna. Este laço continua a
     * execução a partir de cpu->pc até cair num endereço sem código
     * compilado (BIOS, overlay...), quando o runtime para.
     */
    /* Volta aqui (longjmp) quando uma interrupção é entregue ao jogo:
     * cpu->pc já aponta para o handler. */
    /* V56: pilha do EE em posição fixa no cache de dados (quente.h). Antes do
     * setjmp: a volta por longjmp restaura esta mesma posição. */
    PS2_PILHA_EM(PS2_PILHA_JOGO);
    (void)setjmp(g_ps2_volta_ao_laco);
    for (;;) {
        uint32_t alvo = cpu->pc;
        if (!despachar(cpu, alvo) &&
            !ps2_bios_call(cpu, alvo) &&
            !ps2_interp_run(cpu)) {
            return 1;          /* endereço fora do código conhecido */
        }
        /* A função "compilada" era um stub de dado: interpreta (overlay). */
        if (g_ps2_interpretar_em != 0u && cpu->pc == g_ps2_interpretar_em) {
            g_ps2_interpretar_em = 0u;
            if (!ps2_interp_run(cpu)) {
                return 1;      /* não é RAM executável */
            }
        }
    }
}
