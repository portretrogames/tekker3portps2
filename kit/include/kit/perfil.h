/* perfil.h - perfil do EE por amostragem (0.24.0, tirado da Coletânea DK, ps2/perfil_ee.c)
 *
 * Para achar onde o EE gasta o tempo no PS2 real (o PCSX2 não serve para isso). Só em versões de teste:
 *   Makefile:  EE_OBJS += $(KIT_PERFIL_OBJS)
 *   jogo:      kit_perfil_liga(20000);            // num quadro já "quente" (depois do carregamento)
 *              kit_perfil_zona = 1; ...desenho...; kit_perfil_zona = 0;   // opcional
 *   PC:        python3 kit/ferramentas/perfil_resumo.py jogo.log jogo.elf
 *
 * Como funciona: o timer 1 interrompe 2000 vezes por segundo e o tratador conta o EPC (onde o EE
 * estava) em baldes de 64 bytes do código (_ftext.._etext). Ao chegar no número de amostras pedido,
 * uma thread de prioridade 32 imprime no log os KIT_PERFIL_LINHAS baldes mais quentes, em linhas
 * "PERFIL: <endereço> <amostras> <porcentagem>" e no fim "PERFIL: fim". Imprime mesmo com o jogo
 * preso num quadro, desde que o laço preso não desligue as interrupções.
 *
 * Cuidados:
 *  - a thread que chama kit_perfil_liga desce para a prioridade 64 (a do perfil precisa ganhar dela);
 *  - o timer 1 não é usado pelo kit nem pela ps2sdk (os alarmes usam o timer 2/3). Se o port usar o
 *    timer 1 para outra coisa, não ligue o perfil;
 *  - os baldes vêm do malloc: 2 bytes a cada 64 de código (10 MB de código = 320 KB);
 *  - um perfil por execução (os baldes não são liberados); até 65535 amostras (~33 s);
 *  - a thread do perfil imprime com printf enquanto o jogo está parado no meio do que fazia: se o jogo estava
 *    num printf/fio pelo host:, as linhas podem se misturar. É ferramenta de teste: não use em ELF de lançamento.
 *  - o EPC de um tratador de interrupção (VBlank, DMA) cai fora do código do port quando o tratador é
 *    do kernel: aparece na linha "fora do código".
 *  - 0.55.0: "PERFIL: fora por zona: z=n ..." reparte essas amostras pelo valor de kit_perfil_zona na hora.
 *    Quase todas são o EE dormindo à espera do IOP (a thread ociosa do kernel). A camada ps1/ marca as zonas
 *    8 a 15 nas suas entradas (ps1/io.h, PS2_ZONA): mostra quem fez o jogo esperar.
 */
#ifndef KIT_PERFIL_H
#define KIT_PERFIL_H

#ifndef KIT_PERFIL_LINHAS
#define KIT_PERFIL_LINHAS 160
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* zona do jogo agora (0 = qualquer). Com kit_perfil_so_zona(n) só as amostras com kit_perfil_zona == n
 * contam (ex.: medir só o desenho). */
extern volatile int kit_perfil_zona;

/* liga o perfil; imprime sozinho depois de "amostras" amostras (2000 por segundo).
 * Devolve 0 se ligou, -1 se já estava ligado ou faltou memória. */
int kit_perfil_liga(unsigned amostras);
/* conta só as amostras da zona n (chame antes de kit_perfil_liga; -1 = todas, o padrão) */
void kit_perfil_so_zona(int n);
/* amostras contadas até agora (para pôr no log do quadro) */
unsigned kit_perfil_total(void);

#ifdef __cplusplus
}
#endif
#endif
