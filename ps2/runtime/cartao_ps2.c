/*
 * cartao_ps2.c — onde o memory card do PS1 imitado (cartao_ps1.c) fica no
 * PS2 (V59): no memory card do PS2 da porta 1, pasta TEKKEN3PS2, com o
 * icon.sys e o ícone 3D (cartao_icone.h, tools/gerar_icone.py) e a imagem
 * do cartão do PS1 em TEKKEN3.MCR (128 KB, o mesmo formato dos .mcr dos
 * emuladores).
 *
 * Na partida: lê a imagem (ou começa com um cartão formatado, se ainda não
 * há). Durante o jogo: depois que o jogo grava algo e fica 1 s sem gravar,
 * manda uma cópia para o memory card do PS2 em etapas (kit_cartao_passo, um
 * pedaço por VBlank: o jogo não para). Sem memory card do PS2 na porta 1,
 * o jogo vê a porta do cartão vazia.
 *
 * V61 (trazido do port do SOTN, testado lá no console):
 * - cartão trocado, tirado ou posto depois: conferido quando o jogo consulta
 *   o cartão (_card_info, bios_hle.c; no máximo 1 vez por segundo) e antes de
 *   cada gravação. Trocado ou posto: a imagem é lida de novo. A imagem de um
 *   cartão nunca é gravada em outro;
 * - gravação que falhou depois de ~TEKKEN3.MCR ficar completo: a próxima vai
 *   direto em TEKKEN3.MCR (antes começava apagando ~TEKKEN3.MCR, que podia ser
 *   a única cópia inteira); a recuperação só termina com uma gravação boa;
 * - 3 falhas seguidas: tenta de novo em ~30 s (antes desistia até o jogo
 *   gravar outra vez);
 * - o icon.sys vai por último (só com ele o navegador mostra a pasta) e o
 *   ícone 3D também é conferido.
 */
#include "cartao_ps1.h"
#include "cartao_icone.h"
#include "kit/cartao.h"
#include "jogo.h"
#include "jogo_ganchos.h"
#include "telas.h"

#include <string.h>

#define PASTA JOGO_MC_PASTA      /* jogo.h (V62) */
#define IMAGEM JOGO_MC_IMAGEM
#define QUIETO_VB 60u       /* ~1 s sem o jogo gravar */
#define TENTATIVAS 3        /* seguidas; depois espera PAUSA_VB */
#define PAUSA_VB 1800u      /* ~30 s */
#define CONFERIR_VB 60u     /* _card_info confere o cartão no máximo 1 vez por segundo */

/* estado do cartão da porta 1, desde a última leitura */
enum { SEM_CARTAO, PRONTO, ILEGIVEL };

static uint8_t copia[MC_TAM] __attribute__((aligned(64)));
static unsigned salvo, visto, quieto, pausa, desde_conferir;
static int estado = SEM_CARTAO;
static int precisa_icone, falhas, gravando;
static int recuperar;   /* a imagem veio de ~TEKKEN3.MCR: regravar TEKKEN3.MCR direto */

/* 1 = o arquivo do cartão é igual a 'esperado' (lido em 'copia', que só é
 * usada nas gravações, nunca ao mesmo tempo que esta leitura) */
static int igual(const char *caminho, const uint8_t *esperado, int tam)
{
    if (tam <= 0 || tam > (int)sizeof(copia)) return 0;
    return kit_cartao_ler(0, caminho, copia, tam) == tam && memcmp(copia, esperado, (size_t)tam) == 0;
}

/* Lê a imagem do cartão da porta 1 (que acabou de ser conferido). */
static void carregar(void)
{
    int r, r2;
    mc_fechar_todos();                  /* arquivos e procura eram da imagem anterior */
    g_mc_presente = 0;
    estado = ILEGIVEL;
    gravando = falhas = recuperar = 0;
    pausa = 0;
    r = kit_cartao_ler(0, "/" PASTA "/" IMAGEM, g_mc_imagem, MC_TAM);
    if (r != MC_TAM || !mc_valida(g_mc_imagem)) {
        /* sem o arquivo, curto ou estranho: a gravação pode ter parado
         * depois de ~TEKKEN3.MCR (completo) ficar pronto (kit/cartao.h) */
        r2 = kit_cartao_ler(0, "/" PASTA "/~" IMAGEM, g_mc_imagem, MC_TAM);
        if (r2 == MC_TAM && mc_valida(g_mc_imagem)) {
            recuperar = 1;
            r = MC_TAM;
        } else if (r == -4 && (r2 == -4 || (r2 >= 0 && r2 < MC_TAM))) {
            r = -4;     /* nada, ou só o 1º save interrompido no meio: cartão novo */
        } else {
            r = -1;     /* algo ilegível: não mexe */
        }
    }
    if (r == -4) {
        mc_formatar(g_mc_imagem);
    } else if (r != MC_TAM) {
        /* erro de leitura ou imagem estranha: não arrisca gravar por cima de
         * um save que pode estar bom; com este cartão o jogo vê a porta vazia */
        return;
    }
    /* ícone ausente, incompleto ou de outra versão do desenho: grava junto do próximo save */
    precisa_icone = !igual("/" PASTA "/" T3_ICONE_NOME, kT3Icone, (int)sizeof(kT3Icone)) ||
                    !igual("/" PASTA "/icon.sys", kT3IconeSys, (int)sizeof(kT3IconeSys));
    estado = PRONTO;
    g_mc_presente = 1;
    salvo = visto = g_mc_mudou;
    if (recuperar) salvo--;     /* grava logo, direto em TEKKEN3.MCR (ver ps2_cartao_vblank) */
}

void ps2_cartao_iniciar(void)
{
    g_mc_presente = 0;
    estado = SEM_CARTAO;
    desde_conferir = 0;
    if (!kit_cartao_iniciar() || kit_cartao_info(0) < 0) return;
    carregar();
}

/* Confere o cartão da porta 1 e relê a imagem se ele foi trocado (ou posto
 * depois). Um cartão ilegível que continua lá não é relido. 1 = pronto. */
static int conferir_porta1(void)
{
    int r = kit_cartao_info(0);
    desde_conferir = 0;
    if (r == -2) return g_mc_presente;  /* gravando: é o mesmo (conferido ao começar) */
    if (r < 0) {
        mc_fechar_todos();
        g_mc_presente = 0;
        estado = SEM_CARTAO;
        return 0;
    }
    if (r == 1 || estado == SEM_CARTAO) carregar();
    return g_mc_presente;
}

/* _card_info/_card_load do jogo (bios_hle.c). No máximo uma consulta ao
 * memory card do PS2 por segundo: entre elas vale a resposta anterior. */
int ps2_cartao_conferir(int porta)
{
    if (porta != 0) return 0;           /* só a porta 1 tem cartão */
    if (desde_conferir < CONFERIR_VB) return g_mc_presente;
    return conferir_porta1();
}

/* Gravação que não deu certo: continua pendente, a próxima tentativa só
 * depois de ~1 s (ou ~30 s depois de TENTATIVAS seguidas). */
static void falhou(void)
{
    salvo--;
    quieto = 0;
    /* Se a falha veio depois de ~TEKKEN3.MCR ficar completo, TEKKEN3.MCR pode
     * já ter sido apagado: ~TEKKEN3.MCR é a única cópia inteira, e o caminho
     * normal começaria apagando ele. Então a próxima vai direto em
     * TEKKEN3.MCR. ('copia' está livre: a próxima tentativa copia de novo.) */
    if (!recuperar && kit_cartao_ler(0, "/" PASTA "/~" IMAGEM, copia, MC_TAM) == MC_TAM &&
        mc_valida(copia))
        recuperar = 1;
    if (++falhas >= TENTATIVAS) {
        falhas = 0;
        pausa = PAUSA_VB;
    }
}

/* Uma vez por VBlank (video_gs.c). */
void ps2_cartao_vblank(void)
{
    kit_cartao_arquivo a[3];
    int n = 0;
    ps2_telas_quadro();         /* o gancho de quadro do kit/ps1 é este: trapaças e L2+R2+X (telas.c) */
    if (desde_conferir < CONFERIR_VB) desde_conferir++;
    kit_cartao_passo();
    if (!g_mc_presente) return;
    if (gravando && !kit_cartao_ocupado()) {
        gravando = 0;
        if (kit_cartao_resultado() == 1) precisa_icone = falhas = recuperar = 0;
        else falhou();
        return;
    }
    if (pausa) pausa--;
    if (g_mc_mudou != visto) { visto = g_mc_mudou; quieto = 0; return; }
    if (pausa || g_mc_mudou == salvo || gravando || (++quieto < QUIETO_VB && !recuperar)) return;
    /* só grava no mesmo cartão de onde a imagem veio */
    if (!conferir_porta1() || g_mc_mudou == salvo) return;  /* tirado, ilegível ou trocado (relido) */
    memset(a, 0, sizeof(a));
    memcpy(copia, g_mc_imagem, MC_TAM);
    if (precisa_icone) {
        /* o icon.sys por último: só com ele o navegador mostra a pasta */
        a[n].nome = T3_ICONE_NOME; a[n].dados = kT3Icone; a[n].tam = (int)sizeof(kT3Icone); n++;
        a[n].nome = "icon.sys"; a[n].dados = kT3IconeSys; a[n].tam = (int)sizeof(kT3IconeSys); n++;
    }
    /* recuperação: ~TEKKEN3.MCR é a única cópia boa; TEKKEN3.MCR é gravado
     * direto (e continua assim até uma gravação dar certo) */
    a[n].nome = IMAGEM; a[n].dados = copia; a[n].tam = MC_TAM; a[n].direto = recuperar; n++;
    salvo = g_mc_mudou;
    if (kit_cartao_gravar(0, PASTA, a, n)) gravando = 1;
    else falhou();      /* recusado pelo kit (não deveria): conta como falha */
}
