/*
 * c_mips_test.c — executa uma função do jogo e o C que alguém escreveu para ela, com as mesmas entradas sorteadas, e
 * compara o resultado (kit 0.68.0). Licença: MIT. Quem compila o C, monta e roda é ps1/ferramentas/compara_c_mips.py.
 *
 *   c_mips_test <EXE> <c.bin> <endereço da original> <endereço do C> <tipos dos argumentos> <retorno: 0 ou 1> <casos>
 *
 * Os dois lados são código MIPS e rodam no interpretador do kit (interp.c), então a GTE e o atraso de carga do PS1 valem.
 * Cada caso sorteia argumentos, pilha, uma área de memória e a GTE, e as palavras de endereço fixo que a função leu antes.
 * Entrada em que a ORIGINAL trava, desalinha, sai da RAM ou chama a BIOS não vale e é trocada. Confere a RAM (menos a
 * pilha livre e o próprio C), o scratchpad, os registradores da GTE e, se a função devolve algo, o $v0.
 * Passar NÃO é prova: é o que se viu nesses casos. A cobertura (instruções que nunca rodaram) sai junto.
 */
#include <setjmp.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct CPUState;
static void gancho(struct CPUState *cpu, unsigned pc, unsigned ins);
#define KIT_INTERP_GANCHO(cpu, pc, ins) gancho((cpu), (pc), (ins))
#include "../interp.c"

#define VOLTA  0x8000DEA0u          /* ra: chegar aqui = a função acabou */
#define AREA   0x801A0000u          /* memória sorteada, para onde os ponteiros sorteados apontam */
#define AREA_N 0x8000u
#define NOVO   0x801C0000u          /* o C compilado (compara_c_mips.py liga aqui) */
#define FUNDO  0x801E0000u          /* daqui até a pilha: espaço livre das duas funções */
#define PILHA  0x801F0000u
#define PASSOS 400000u

static sigjmp_buf fora;
static const char *motivo;
static unsigned passos;
static uint32_t ini_orig;
static int na_original;
static uint8_t rodou[4096];

static __attribute__((noreturn)) void invalida(const char *m) { motivo = m; siglongjmp(fora, 1); }

static void abortou(int s) { (void)s; invalida("instrução que o PS1 não tem"); }     /* erro() do interp.c */

static uint64_t semente = 88172645463325252ull;
static uint32_t sorteio(void)
{
    semente ^= semente << 13; semente ^= semente >> 7; semente ^= semente << 17;
    return (uint32_t)(semente >> 16);
}

/* palavras de endereço fixo que a original leu (variáveis do jogo): metade dos casos seguintes troca o valor */
static uint32_t fixas[256];
static unsigned n_fixas;
static void leu(uint32_t a)
{
    unsigned i;
    a = 0x80000000u | (a & PS2_RAM_MASK & ~3u);
    if (a >= AREA) return;
    for (i = 0; i < n_fixas; i++) if (fixas[i] == a) return;
    if (n_fixas < 256u) fixas[n_fixas++] = a;
}

static void gancho(CPUState *c, unsigned pc, unsigned ins)
{
    uint32_t op = ins >> 26, k = (pc - ini_orig) / 4u;
    if (++passos > PASSOS) invalida("não terminou");
    if (na_original && pc >= ini_orig && k < sizeof rodou) rodou[k] = 1;
    if (op >= 0x20u) {
        uint32_t a = c->gpr[(ins >> 21) & 31u] + (uint32_t)(int32_t)(int16_t)ins;
        unsigned n = (op == 0x21u || op == 0x25u || op == 0x29u) ? 1u : (op == 0x23u || op == 0x2Bu || op == 0x32u || op == 0x3Au) ? 3u : 0u;
        if (a & n) invalida("endereço desalinhado");
        if (ps2_ram_hit(a)) { if (na_original && (op < 0x28u || op == 0x32u)) leu(a); }
        else if ((a & 0x1FFFFC00u) != 0x1F800000u) invalida("acesso fora da RAM");
    } else if ((ins & 0xFC00003Fu) == 0x0Du) invalida("break");
}

/* fora da RAM só existe o scratchpad (o gancho já barrou o resto) */
uint8_t  psx_read_byte(uint32_t a)  { return g_ps2_scratchpad[a & 0x3FFu]; }
uint16_t psx_read_half(uint32_t a)  { uint16_t v; memcpy(&v, &g_ps2_scratchpad[a & 0x3FEu], 2); return v; }
uint32_t psx_read_word(uint32_t a)  { uint32_t v; memcpy(&v, &g_ps2_scratchpad[a & 0x3FCu], 4); return v; }
void psx_write_byte(uint32_t a, uint8_t v)  { g_ps2_scratchpad[a & 0x3FFu] = v; }
void psx_write_half(uint32_t a, uint16_t v) { memcpy(&g_ps2_scratchpad[a & 0x3FEu], &v, 2); }
void psx_write_word(uint32_t a, uint32_t v) { memcpy(&g_ps2_scratchpad[a & 0x3FCu], &v, 4); }
int  psx_syscall(CPUState *c, uint32_t cod) { (void)c; (void)cod; invalida("syscall"); }
void ps2_irq_poll(CPUState *c, uint32_t pc) { (void)c; (void)pc; }
int  psx_game_is_function_entry(uint32_t a) { return a == VOLTA; }
int  psx_game_text_native_ok(uint32_t a) { return a == VOLTA; }
const Ps2NatOverlay ps2_nat_overlays[1] = { { 0 } };
const unsigned ps2_nat_n_overlays = 0;
int  ps2_nat_executar_overlay(CPUState *c, uint32_t i, void (*f)(CPUState *)) { (void)c; (void)i; (void)f; return 0; }

/* 1 se a função voltou para quem a chamou */
static int roda(CPUState *c, uint32_t pc)
{
    passos = 0; motivo = NULL;
    if (sigsetjmp(fora, 1)) return 0;
    c->pc = pc;
    if (!ps2_interp_run(c)) { motivo = "endereço inicial fora da RAM"; return 0; }
    if (c->pc != VOLTA) { motivo = "saiu da RAM ou chamou a BIOS"; return 0; }
    return 1;
}

static uint32_t constantes[256];
static unsigned n_const;

static uint32_t valor(void)
{
    switch (sorteio() % 9u) {
    case 0: return sorteio() % 8u;
    case 1: return sorteio() % 256u;
    case 2: return sorteio() & 0xFFFFu;
    case 3: return sorteio();
    case 4: return 0u - sorteio() % 16u;
    case 5: if (n_const) return constantes[sorteio() % n_const] + sorteio() % 3u - 1u;   /* fall through */
    default: return AREA + (sorteio() % (AREA_N / 2u) & ~3u);
    }
}

static uint32_t ajusta(uint32_t v, char t)
{
    switch (t) {
    case 'b': return (uint32_t)(int32_t)(int8_t)v;
    case 'B': return v & 0xFFu;
    case 'h': return (uint32_t)(int32_t)(int16_t)v;
    case 'H': return v & 0xFFFFu;
    case 'p': return sorteio() % 8u ? AREA + (sorteio() % (AREA_N / 2u) & ~3u) : v;
    default:  return v;
    }
}

static uint8_t *P(uint32_t a) { return &g_ps1_ram[a & PS2_RAM_MASK]; }
static void w32(uint32_t a, uint32_t v) { memcpy(P(a), &v, 4); }

int main(int argc, char **argv)
{
    static uint8_t exe[0x200800], novo[0x20000], limpa[PS2_RAM_SIZE], ram0[PS2_RAM_SIZE], ram1[PS2_RAM_SIZE], sp0[0x400], sp1[0x400];
    uint32_t end_c, base, tam, i;
    size_t n, nn;
    unsigned casos, validos = 0, t, fim, nunca = 0;
    const char *tipos;
    int volta_algo;
    FILE *f;
    if (argc != 8) { fprintf(stderr, "uso: ver ps1/ferramentas/compara_c_mips.py\n"); return 2; }
    if (!(f = fopen(argv[1], "rb"))) return 2;
    n = fread(exe, 1, sizeof exe, f); fclose(f);
    if (!(f = fopen(argv[2], "rb"))) return 2;
    nn = fread(novo, 1, sizeof novo, f); fclose(f);
    if (n < 0x800u || memcmp(exe, "PS-X EXE", 8) || nn >= sizeof novo) return 2;
    signal(SIGABRT, abortou);
    ini_orig = (uint32_t)strtoul(argv[3], NULL, 16); end_c = (uint32_t)strtoul(argv[4], NULL, 16);
    tipos = argv[5]; volta_algo = atoi(argv[6]); casos = (unsigned)atoi(argv[7]);
    memcpy(&base, exe + 0x18, 4); memcpy(&tam, exe + 0x1C, 4);
    if (tam > n - 0x800u) tam = (uint32_t)(n - 0x800u);
    if ((base & 0x1FFFFFFFu) + tam > (AREA & 0x1FFFFFFFu)) { printf("NAO_SERVE executável chega à memória de teste\n"); return 0; }
    memcpy(&limpa[base & PS2_RAM_MASK], exe + 0x800, tam);
    memcpy(&limpa[NOVO & PS2_RAM_MASK], novo, nn);
    /* tamanho da original (até o "jr ra" que nenhum desvio pula) e as constantes dela */
    for (fim = 0, i = 0; fim < sizeof rodou; fim++) {
        uint32_t w, op;
        memcpy(&w, &limpa[(ini_orig + 4u * fim) & PS2_RAM_MASK], 4); op = w >> 26;
        if ((op == 1u || (op >= 4u && op <= 7u)) && (int16_t)w > 0 && fim + 1u + (w & 0xFFFFu) > i) i = fim + 1u + (w & 0xFFFFu);
        if (op == 2u) { uint32_t k = ((w & 0x3FFFFFFu) - ((ini_orig & 0xFFFFFFFu) >> 2)); if (k < sizeof rodou && k > i) i = k; }
        if (op >= 8u && op <= 14u && n_const < 256u) constantes[n_const++] = (uint32_t)(int32_t)(int16_t)w;
        if (w == 0x03E00008u && fim >= i) { fim += 2u; break; }
    }
    for (t = 0; validos < casos && t < casos * 20u; t++) {
        CPUState a, b;
        unsigned tipo = (unsigned)strlen(tipos);
        memcpy(g_ps1_ram, limpa, PS2_RAM_SIZE);
        memset(&a, 0, sizeof a);
        for (i = 1; i < 32u; i++) a.gpr[i] = sorteio();
        for (i = 0; i < AREA_N; i += 4u) w32(AREA + i, valor());
        for (i = 0; i < 0x400u; i += 4u) { uint32_t v = valor(); memcpy(&g_ps2_scratchpad[i], &v, 4); }
        for (i = 0; i < 0x800u; i += 4u) w32(PILHA - 0x800u + i, sorteio());
        if (t & 1u) for (i = 0; i < n_fixas; i++) if (sorteio() & 1u) w32(fixas[i], valor());
        for (i = 0; i < 32u; i++) { gte_write_data(&a, (uint8_t)i, t & 2u ? sorteio() : valor() & 0x0FFF0FFFu); gte_write_ctrl(&a, (uint8_t)i, t & 2u ? sorteio() : valor() & 0x0FFF0FFFu); }
        for (i = 0; i < 4u; i++) a.gpr[4u + i] = ajusta(valor(), i < tipo ? tipos[i] : 'i');
        for (i = 4; i < 12u; i++) w32(PILHA + 4u * i, ajusta(valor(), i < tipo ? tipos[i] : 'i'));
        a.gpr[28] = base; a.gpr[29] = PILHA; a.gpr[31] = VOLTA;
        b = a;
        memcpy(ram0, g_ps1_ram, PS2_RAM_SIZE); memcpy(sp0, g_ps2_scratchpad, 0x400u);
        na_original = 1;
        if (!roda(&a, ini_orig)) continue;
        na_original = 0;
        validos++;
        memcpy(ram1, g_ps1_ram, PS2_RAM_SIZE); memcpy(sp1, g_ps2_scratchpad, 0x400u);
        memcpy(g_ps1_ram, ram0, PS2_RAM_SIZE); memcpy(g_ps2_scratchpad, sp0, 0x400u);
        if (!roda(&b, end_c)) { printf("DIFERENTE no caso %u o C não volta (%s)", validos, motivo); goto entradas; }
        memset(P(FUNDO), 0, PILHA + 16u - FUNDO); memset(&ram1[FUNDO & PS2_RAM_MASK], 0, PILHA + 16u - FUNDO);
        for (i = 0; i < PS2_RAM_SIZE && ram1[i] == g_ps1_ram[i]; i++) ;
        if (i < PS2_RAM_SIZE) { printf("DIFERENTE no caso %u memória em %08X: original %02X, C %02X", validos, 0x80000000u + i, ram1[i], g_ps1_ram[i]); goto entradas; }
        if (memcmp(sp1, g_ps2_scratchpad, 0x400u)) { printf("DIFERENTE no caso %u scratchpad", validos); goto entradas; }
        if (memcmp(a.gte_data, b.gte_data, sizeof a.gte_data) || memcmp(a.gte_ctrl, b.gte_ctrl, sizeof a.gte_ctrl)) { printf("DIFERENTE no caso %u GTE", validos); goto entradas; }
        if (volta_algo && a.gpr[2] != b.gpr[2]) { printf("DIFERENTE no caso %u retorno: original %08X, C %08X", validos, a.gpr[2], b.gpr[2]); goto entradas; }
        continue;
entradas:
        printf(" (caso sorteado %u)\n", t);
        return 1;
    }
    for (i = 0; i < fim; i++) { uint32_t w; memcpy(&w, &limpa[(ini_orig + 4u * i) & PS2_RAM_MASK], 4); if (w && !rodou[i]) nunca++; }
    if (validos < 5u) { printf("SEM_ENTRADA só %u de %u entradas serviram (última: %s)\n", validos, t, motivo ? motivo : "-"); return 0; }
    printf("IGUAL %u casos, %u de %u instruções nunca rodaram\n", validos, nunca, fim);
    return 0;
}
