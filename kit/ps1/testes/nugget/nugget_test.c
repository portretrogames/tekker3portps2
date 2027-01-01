/*
 * nugget_test.c — roda no PC os programas de teste do nugget (github.com/pcsx-redux/nugget, MIT) no interpretador
 * do kit (ps1/interp.c), com o hardware (io.c, cdrom.c, pad.c, gpu.c...) e a BIOS (bios_hle.c) do kit.
 *
 *   nugget_test <teste.ps-exe> [--disco PASTA] [--limite MILHOES] [--trilha] [argumentos para o teste...]
 *
 * O texto que o teste manda para a BIOS (putchar) sai na saída padrão. Os argumentos chegam ao teste pelo PCDRV
 * (break 0,0x101..0x105, arquivo "args://"), que é como ele os procura: "--cester-test=NOME" roda um caso só.
 * O programa acaba no "break 4" ou na escrita em 1F802082 (código de saída do teste), no limite de instruções (3)
 * ou quando o kit para (abort: 4, com o PC).
 *
 * O relógio é virtual: 1 ciclo do PS1 por instrução, mais 5 por carga da RAM e 2 por acesso a registrador. Não é o
 * tempo de um PS1; serve para o resultado ser o mesmo em toda rodada.
 * io.c e interp.c entram por #include para usar esse relógio e o gancho por instrução.
 */
#include <time.h>
#undef CLOCKS_PER_SEC
#define CLOCKS_PER_SEC 33868800                       /* clock() = ciclos do PS1, exato */
#define clock relogio_ps1
static unsigned long long ciclos;
static clock_t relogio_ps1(void) { return (clock_t)ciclos; }
#include "../../io.c"

struct CPUState;
static void gancho(struct CPUState *cpu, uint32_t pc, uint32_t ins);
#define KIT_INTERP_GANCHO(cpu, pc, ins) gancho((cpu), (pc), (ins))
#include "../../interp.c"

#include <signal.h>
#include <unistd.h>
#include "../../exe.h"

static unsigned long long n_ins, limite = 400000000ull;
static uint32_t ult_pc, trilha[64];
static int trilha_ligada, saindo;
static char args[1024];
static int args_n, args_pos;
static CPUState cpu;

void ps2_video_vblank(void) {}
int  psx_game_is_function_entry(uint32_t a) { (void)a; return 0; }
int  psx_game_text_native_ok(uint32_t a) { (void)a; return 0; }
void ps2_despacho_paginas_de_codigo(void) {}
void ps2_cartao_vblank(void) {}
const Ps2NatOverlay ps2_nat_overlays[1] = { { 0 } };
const unsigned ps2_nat_n_overlays = 0;
int  ps2_nat_executar_overlay(CPUState *c, uint32_t i, void (*f)(CPUState *)) { (void)c; (void)i; (void)f; return 0; }

static void estado(const char *motivo)
{
    unsigned i;
    fflush(stdout);
    printf("\nNUGGET: %s em pc=%08x ra=%08x sp=%08x depois de %llu instrucoes\n", motivo, (unsigned)ult_pc,
           (unsigned)cpu.gpr[31], (unsigned)cpu.gpr[29], n_ins);
    if (trilha_ligada)
        for (i = 0; i < 64u; i++) printf("  %08x%s", (unsigned)trilha[(n_ins + 1u + i) & 63u], (i & 7u) == 7u ? "\n" : "");
    fflush(stdout);
}

static __attribute__((noreturn)) void sair(int cod) { fflush(stdout); _exit(cod); }

static void parou(int s)
{
    (void)s;
    if (saindo++) _exit(4);
    estado("PAROU (abort do kit)");
    sair(4);
}

/* PCDRV: só o "arquivo" args:// (os argumentos do teste, cada um terminado em 0) */
static void pcdrv(CPUState *c, uint32_t cod)
{
    uint32_t *r = c->gpr;
    switch (cod) {
    case 0x101: if (args_n) r[2] = 0; break;
    case 0x103: args_pos = 0; r[2] = 0; r[3] = 1; break;
    case 0x104: r[2] = 0; break;
    case 0x105: {
        uint32_t i, n = r[6];
        for (i = 0; i < n && args_pos < args_n; i++) psx_write_byte(r[7] + i, (uint8_t)args[args_pos++]);
        r[2] = 0; r[3] = i;
        break; }
    }
}

static void gancho(CPUState *c, uint32_t pc, uint32_t ins)
{
    uint32_t op = ins >> 26;
    ult_pc = pc;
    ciclos++;
    trilha[++n_ins & 63u] = pc;
    if (n_ins > limite) { estado("LIMITE de instrucoes"); sair(3); }
    if (op >= 0x20u) {                                         /* cargas e escritas */
        uint32_t a = c->gpr[(ins >> 21) & 31u] + (uint32_t)(int32_t)(int16_t)ins;
        if (ps2_ram_hit(a)) { if (op < 0x28u || op == 0x32u) ciclos += 5u; }
        else if (ps2_io_hit(a)) {
            ciclos += 2u;
            if (op == 0x29u && (a & 0x1FFFFFFFu) == 0x1F802082u) sair((int)(c->gpr[(ins >> 16) & 31u] & 0xFFu));
        }
    } else if ((ins & 0xFC00003Fu) == 0x0Du) {                 /* BREAK */
        uint32_t c1 = (ins >> 16) & 0x3FFu, c2 = (ins >> 6) & 0x3FFu;
        if (c1 == 4u) sair((int)(c->gpr[4] & 0xFFu));
        if (c1 == 0u) pcdrv(c, c2);
    }
}

int main(int argc, char **argv)
{
    Ps1Exe e;
    const char *exe = NULL, *disco_pasta = NULL;
    int i;
    args_n = 1 + snprintf(args, sizeof args, "PSX.EXE");
    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--disco") && i + 1 < argc) disco_pasta = argv[++i];
        else if (!strcmp(argv[i], "--limite") && i + 1 < argc) limite = strtoull(argv[++i], NULL, 0) * 1000000ull;
        else if (!strcmp(argv[i], "--trilha")) trilha_ligada = 1;
        else if (!exe) exe = argv[i];
        else if (args_n + (int)strlen(argv[i]) + 1 < (int)sizeof args)
            args_n += 1 + snprintf(args + args_n, sizeof args - (size_t)args_n, "%s", argv[i]);
    }
    if (!exe) { fprintf(stderr, "uso: nugget_test teste.ps-exe [--disco pasta/] [--limite milhoes] [args]\n"); return 2; }
    signal(SIGABRT, parou);
    signal(SIGSEGV, parou);
    memset(&cpu, 0, sizeof cpu);
    ps2_memory_init(&cpu);
    if (disco_pasta && !ps2_cdrom_abrir(disco_pasta)) { fprintf(stderr, "disco nao abriu em %s\n", disco_pasta); return 2; }
    if (!ps1_exe_carregar_arquivo(exe, &e)) { fprintf(stderr, "nao carregou %s\n", exe); return 2; }
    ps1_exe_registradores(&cpu, &e);
    cpu.gpr[31] = 0;
    (void)setjmp(g_ps2_volta_ao_laco);
    for (;;) {                                                 /* o mesmo laço do main.c do modelo de port */
        uint32_t alvo = cpu.pc;
        ciclos += 40u;                                         /* a BIOS também leva tempo (WaitEvent espera aqui) */
        if (++n_ins > limite) { ult_pc = alvo; estado("LIMITE de instrucoes"); sair(3); }
        if (!ps2_bios_call(&cpu, alvo) && !ps2_interp_run(&cpu)) {
            ult_pc = alvo; estado("PAROU (salto para fora da RAM)"); sair(4);
        }
    }
}
