/* gte_fuzz_kit.c — confere o kit/ps1/gte.c contra um PS1 DE VERDADE (kit 0.18.0, 04/12/2026).
 *
 * O log do gte-fuzz do ps1-tests (JaCzekanski, MIT; gte-fuzz/gte_valid_0xc0ffee_50.log) foi gravado num console:
 * para cada teste, os 64 registradores do GTE escritos ("> r[i]"), o comando, e os 64 lidos depois ("< r[i]").
 * Aqui os mesmos valores entram no gte.c do kit e a leitura é comparada registrador a registrador, com o caminho
 * rápido e com o completo (g_gte_rapido).
 *
 * uso: gte_fuzz_kit <gte_valid_...log> [-v]   (sai com 1 se algum registrador diferir)
 * compilar (preparar.sh faz): gcc -std=gnu11 -O2 -I<kit>/ps1 -I<runtime do psxrecomp>/include gte.c gte_fuzz_kit.c */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cpu_state.h"

uint32_t gte_read_data(CPUState *cpu, uint8_t reg);
uint32_t gte_read_ctrl(CPUState *cpu, uint8_t reg);
void gte_write_data(CPUState *cpu, uint8_t reg, uint32_t valor);
void gte_write_ctrl(CPUState *cpu, uint8_t reg, uint32_t valor);
void gte_execute(CPUState *cpu, uint32_t cmd);
extern int g_gte_rapido;

static const char *nome_reg(int i)
{
    static const char *const n[64] = {
        "VXY0","VZ0","VXY1","VZ1","VXY2","VZ2","RGBC","OTZ","IR0","IR1","IR2","IR3","SXY0","SXY1","SXY2","SXYP",
        "SZ0","SZ1","SZ2","SZ3","RGB0","RGB1","RGB2","RES1","MAC0","MAC1","MAC2","MAC3","IRGB","ORGB","LZCS","LZCR",
        "RT11","RT13","RT22","RT31","RT33","TRX","TRY","TRZ","L11","L13","L22","L31","L33","RBK","GBK","BBK",
        "LR1","LR3","LG2","LB1","LB3","RFC","GFC","BFC","OFX","OFY","H","DQA","DQB","ZSF3","ZSF4","FLAG"};
    return n[i & 63];
}

typedef struct { uint32_t ent[64], sai[64], cmd; char nome[16]; int ok_ent, ok_sai, num; } Teste;

int main(int argc, char **argv)
{
    if (argc < 2) { fprintf(stderr, "uso: %s <gte_valid_...log> [-v]\n", argv[0]); return 2; }
    int verb = argc > 2 && !strcmp(argv[2], "-v");
    FILE *f = fopen(argv[1], "r");
    if (!f) { perror(argv[1]); return 2; }
    static Teste t[4096];
    int n = 0;
    char l[256];
    Teste *c = NULL;
    while (fgets(l, sizeof l, f)) {
        int i, num; unsigned v, op, sf, lm, tx, vx, mx; char nome[16];
        if (sscanf(l, "Test %d", &num) == 1) {
            if (n >= (int)(sizeof t / sizeof t[0])) break;
            c = &t[n++]; memset(c, 0, sizeof *c); c->num = num;
        } else if (c && sscanf(l, "> r[%d] = 0x%x", &i, &v) == 2 && i >= 0 && i < 64) {
            c->ent[i] = v; c->ok_ent++;
        } else if (c && sscanf(l, "< r[%d] = 0x%x", &i, &v) == 2 && i >= 0 && i < 64) {
            c->sai[i] = v; c->ok_sai++;
        } else if (c && sscanf(l, "GTE 0x%x %15s (sf=%u, lm=%u, tx=%u, vx=%u, mx=%u)", &op, nome, &sf, &lm, &tx, &vx, &mx) == 7) {
            c->cmd = (op & 63u) | (lm & 1u) << 10 | (tx & 3u) << 13 | (vx & 3u) << 15 | (mx & 3u) << 17 | (sf & 1u) << 19;
            snprintf(c->nome, sizeof c->nome, "%s", nome);
        }
    }
    fclose(f);
    int falhas_total = 0;
    for (int rapido = 1; rapido >= 0; rapido--) {
        g_gte_rapido = rapido;
        int por_cmd_ok[64] = {0}, por_cmd_n[64] = {0}, regs_errados[64] = {0}, testes = 0, falhas = 0;
        char nomes[64][16] = {{0}};
        for (int k = 0; k < n; k++) {
            Teste *x = &t[k];
            if (x->ok_ent != 64 || x->ok_sai != 64 || !x->nome[0]) continue;
            CPUState cpu; memset(&cpu, 0, sizeof cpu);
            for (int i = 0; i < 64; i++) {   /* na ordem do teste: mtc2 0..31, depois ctc2 0..31 */
                if (i < 32) gte_write_data(&cpu, (uint8_t)i, x->ent[i]);
                else gte_write_ctrl(&cpu, (uint8_t)(i - 32), x->ent[i]);
            }
            gte_execute(&cpu, x->cmd);
            int op = (int)(x->cmd & 63u), erros = 0;
            snprintf(nomes[op], sizeof nomes[op], "%s", x->nome);
            for (int i = 0; i < 64; i++) {
                uint32_t r = i < 32 ? gte_read_data(&cpu, (uint8_t)i) : gte_read_ctrl(&cpu, (uint8_t)(i - 32));
                if (r != x->sai[i]) {
                    erros++; regs_errados[i]++;
                    if (verb && rapido) printf("teste %d %s cmd=%08x %s: kit %08x, PS1 %08x\n", x->num, x->nome, x->cmd, nome_reg(i), r, x->sai[i]);
                }
            }
            testes++; por_cmd_n[op]++;
            if (erros) falhas++; else por_cmd_ok[op]++;
        }
        if (testes == 0) { printf("ERRO: nenhum teste completo no log (formato mudou?)\n"); return 1; }
        if (rapido && testes != n) printf("aviso: %d caso(s) incompleto(s) no log ficaram de fora\n", n - testes);
        printf("== caminho %s: %d de %d testes iguais ao PS1\n", rapido ? "rápido (g_gte_rapido=1, o do port)" : "completo (g_gte_rapido=0)", testes - falhas, testes);
        for (int op = 0; op < 64; op++)
            if (por_cmd_n[op]) printf("   0x%02x %-6s %3d/%-3d%s\n", op, nomes[op], por_cmd_ok[op], por_cmd_n[op], por_cmd_ok[op] == por_cmd_n[op] ? "" : "  <-- difere");
        int algum = 0;
        for (int i = 0; i < 64; i++) if (regs_errados[i]) { if (!algum++) printf("   registradores diferentes:"); printf(" %s(%d)", nome_reg(i), regs_errados[i]); }
        if (algum) printf("\n");
        falhas_total += falhas;
    }
    return falhas_total ? 1 : 0;
}
