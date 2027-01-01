/*
 * nativa_overlay_test.c — confere, no PC, quando o interpretador troca um overlay pela versão nativa
 * (interp.c + soma_codigo.h). Ligar com o nativo.c do port; o código original vem do arquivo do
 * "nativo.py --codigos" (só no PC).
 * Para cada overlay da tabela: o original é aceito em toda chamada; com um byte trocado (cada byte do
 * trecho; no primeiro e no último, os 255 valores) o interpretador recusa e segue interpretando; desfeita a
 * troca, volta a aceitar; no endereço espelhado (0xA0...) continua recusado, como sempre foi.
 */
#include <stdio.h>
#include <string.h>
#include "../interp.c"

/* o que o interpretador pede do port e aqui nunca é chamado */
int  psx_game_is_function_entry(uint32_t a) { (void)a; return 0; }
int  psx_game_text_native_ok(uint32_t a) { (void)a; return 0; }
int  psx_syscall(CPUState *c, uint32_t k) { (void)c; (void)k; return 0; }
void ps2_irq_poll(CPUState *c, uint32_t pc) { (void)c; (void)pc; }
int  psx_dispatch_game_compiled(CPUState *c, uint32_t a) { (void)c; (void)a; return 0; }
int  ps2_nat_executar(CPUState *c, uint32_t i, void (*f)(CPUState *)) { (void)c; (void)i; (void)f; return 0; }

static unsigned chamadas;
int ps2_nat_executar_overlay(CPUState *c, uint32_t i, void (*f)(CPUState *)) { (void)c; (void)i; (void)f; chamadas++; return 1; }

static int testar(const uint32_t *const *cods, unsigned n_cods)
{
    static CPUState c;
    unsigned i, erros = 0;
    unsigned long bytes = 0, trocas = 0;
    if (n_cods != ps2_nat_n_overlays) { printf("nativa_overlay_test: %u códigos para %u overlays\n", n_cods, ps2_nat_n_overlays); return 1; }
    for (i = 0; i < n_cods; i++) {
        const Ps2NatOverlay *o = &ps2_nat_overlays[i];
        uint8_t *p = &g_ps1_ram[o->ini & 0x1FFFFFu];
        uint32_t k, v, tam = o->n * 4u;
        memcpy(p, cods[i], tam);
        if (!nativa_overlay(&c, o->ini) || chamadas != 1u) { printf("overlay %08X: recusou o original\n", (unsigned)o->ini); erros++; }
        if (nativa_overlay(&c, o->ini ^ 0x20000000u)) { printf("overlay %08X: aceitou outro endereço\n", (unsigned)o->ini); erros++; }
        for (k = 0; k < tam; k++) {
            int todos = k == 0u || k == tam - 1u;
            for (v = 1; v < 256u; v++) {
                p[k] ^= (uint8_t)(todos ? v : 1u + (k * 73u) % 255u);
                if (nativa_overlay(&c, o->ini)) { printf("overlay %08X: aceitou o byte %u trocado\n", (unsigned)o->ini, (unsigned)k); erros++; }
                memcpy(p, cods[i], tam);
                trocas++;
                if (!todos) break;
            }
            if (!nativa_overlay(&c, o->ini)) { printf("overlay %08X: não voltou a aceitar\n", (unsigned)o->ini); erros++; }
            bytes++;
        }
        chamadas = 0;
    }
    printf("nativa_overlay_test: %u overlay(s), %lu bytes trocados um a um, %lu trocas, %u erro(s)\n", n_cods, bytes, trocas, erros);
    return erros ? 1 : 0;
}

#include CODIGOS       /* -DCODIGOS='"arquivo do --codigos"' */
int main(void) { return testar(ps2_ovl_codigos, ps2_ovl_n_codigos); }
