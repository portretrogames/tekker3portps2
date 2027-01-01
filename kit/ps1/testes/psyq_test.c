/*
 * psyq_test.c — confere a camada Psy-Q nativa (ps1/psyq.c) contra o código
 * original do jogo (kit 0.42.0; 0.43.0: LIBGTE de matrizes e LIBGPU). Licença: MIT.
 *
 *   psyq_test <executável PS-X EXE> <tools/psyq.txt>
 *
 * Para cada função da lista: carrega o EXE na RAM do PS1, sorteia entradas
 * (registradores, memória, strings, estado da GTE) e roda a função ORIGINAL
 * num interpretador MIPS pequeno daqui (só as instruções que essas funções
 * usam; qualquer outra para o teste) e a NATIVA, a partir do mesmo estado.
 * Confere a RAM inteira (2 MB), o scratchpad, os 64 registradores da GTE e
 * os registradores da CPU (menos os temporários que a nativa declara livres).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "psyq.h"
#include "ram.h"
#include "fast_memory.h"

extern uint32_t gte_read_data(CPUState *cpu, uint8_t reg);
extern uint32_t gte_read_ctrl(CPUState *cpu, uint8_t reg);
extern void gte_write_data(CPUState *cpu, uint8_t reg, uint32_t val);
extern void gte_write_ctrl(CPUState *cpu, uint8_t reg, uint32_t val);
extern void gte_execute(CPUState *cpu, uint32_t cmd);

#define VOLTA 0x8000DEA0u        /* ra das chamadas: o interpretador para aqui */
#define AREA  0x801C0000u        /* memória de teste (acima dos EXE dos ports) */

static uint32_t semente = 12345u;
static uint32_t sorteio(void) { semente = semente * 1103515245u + 12345u; return (semente >> 8) ^ (semente << 21); }

/* ---- interpretador MIPS (subconjunto) ---- */
static int falhou;

/* 0.62.0: palavras de endereço fixo (variável do jogo ou da biblioteca) que a original leu. No EXE elas costumam ser zero,
 * e aí ler o endereço errado dá o mesmo resultado: nos sorteios seguintes ganham valores quaisquer (ver main).
 * Tabela constante também é sorteada: função que a copie para dentro do C será reprovada; conferir essa à mão. */
#define MAX_FIXAS 64u
static uint32_t fixas[MAX_FIXAS];
static unsigned n_fixas;
static void leu(uint32_t a)
{
    unsigned i;
    a &= 0x1FFFFFFCu;
    if (a >= (AREA & PS2_RAM_MASK)) return;                  /* área de teste, pilha, scratchpad, hardware */
    for (i = 0; i < n_fixas; i++) if (fixas[i] == a) return;
    if (n_fixas < MAX_FIXAS) fixas[n_fixas++] = a;
}

static void um(CPUState *c, uint32_t pc, uint32_t w)
{
    uint32_t op = w >> 26, rs = (w >> 21) & 31u, rt = (w >> 16) & 31u, rd = (w >> 11) & 31u;
    uint32_t sh = (w >> 6) & 31u, fn = w & 63u;
    uint32_t imm = (uint32_t)(int32_t)(int16_t)(w & 0xFFFFu), *r = c->gpr;
    uint32_t end = r[rs] + imm;
    if ((op >= 0x20u && op <= 0x25u) || op == 0x32u) leu(end);
    switch (op) {
    case 0x00:
        switch (fn) {
        case 0x00: r[rd] = r[rt] << sh; break;                          /* sll */
        case 0x02: r[rd] = r[rt] >> sh; break;                          /* srl */
        case 0x03: r[rd] = (uint32_t)((int32_t)r[rt] >> sh); break;     /* sra */
        case 0x20: case 0x21: r[rd] = r[rs] + r[rt]; break;             /* add (sem estouro aqui), addu */
        case 0x22: case 0x23: r[rd] = r[rs] - r[rt]; break;             /* sub (idem), subu */
        case 0x07: r[rd] = (uint32_t)((int32_t)r[rt] >> (r[rs] & 31u)); break;   /* srav */
        case 0x24: r[rd] = r[rs] & r[rt]; break;                        /* and */
        case 0x25: r[rd] = r[rs] | r[rt]; break;                        /* or */
        case 0x2A: r[rd] = (int32_t)r[rs] < (int32_t)r[rt]; break;      /* slt */
        case 0x2B: r[rd] = r[rs] < r[rt]; break;                        /* sltu */
        case 0x26: r[rd] = r[rs] ^ r[rt]; break;                        /* xor */
        case 0x27: r[rd] = ~(r[rs] | r[rt]); break;                     /* nor */
        case 0x04: r[rd] = r[rt] << (r[rs] & 31u); break;               /* sllv */
        case 0x06: r[rd] = r[rt] >> (r[rs] & 31u); break;               /* srlv */
        case 0x10: r[rd] = c->hi; break;                                /* mfhi */
        case 0x12: r[rd] = c->lo; break;                                /* mflo */
        case 0x19: { uint64_t m = (uint64_t)r[rs] * r[rt]; c->lo = (uint32_t)m; c->hi = (uint32_t)(m >> 32); } break;   /* multu */
        case 0x18: { int64_t m = (int64_t)(int32_t)r[rs] * (int32_t)r[rt]; c->lo = (uint32_t)m; c->hi = (uint32_t)((uint64_t)m >> 32); } break;   /* mult */
        default: goto ruim;
        }
        break;
    case 0x08: case 0x09: r[rt] = r[rs] + imm; break;                   /* addi (sem estouro aqui), addiu */
    case 0x0A: r[rt] = (int32_t)r[rs] < (int32_t)imm; break;            /* slti */
    case 0x0B: r[rt] = r[rs] < imm; break;                              /* sltiu */
    case 0x0E: r[rt] = r[rs] ^ (w & 0xFFFFu); break;                    /* xori */
    case 0x0C: r[rt] = r[rs] & (w & 0xFFFFu); break;                    /* andi */
    case 0x0D: r[rt] = r[rs] | (w & 0xFFFFu); break;                    /* ori */
    case 0x0F: r[rt] = w << 16; break;                                  /* lui */
    case 0x20: r[rt] = (uint32_t)(int32_t)(int8_t)ps2_fast_read_byte(end); break;   /* lb */
    case 0x23: r[rt] = ps2_fast_read_word(end); break;                  /* lw */
    case 0x21: r[rt] = (uint32_t)(int32_t)(int16_t)ps2_fast_read_half(end); break;  /* lh */
    case 0x25: r[rt] = ps2_fast_read_half(end); break;                  /* lhu */
    case 0x29: ps2_fast_write_half(end, (uint16_t)r[rt]); break;        /* sh */
    case 0x24: r[rt] = ps2_fast_read_byte(end); break;                  /* lbu */
    case 0x28: ps2_fast_write_byte(end, (uint8_t)r[rt]); break;         /* sb */
    case 0x2B: ps2_fast_write_word(end, r[rt]); break;                  /* sw */
    case 0x32: gte_write_data(c, (uint8_t)rt, ps2_fast_read_word(end)); break;      /* lwc2 */
    case 0x3A: ps2_fast_write_word(end, gte_read_data(c, (uint8_t)rt)); break;      /* swc2 */
    case 0x12:
        if (rs & 0x10u) { gte_execute(c, w & 0x1FFFFFFu); break; }      /* comando */
        switch (rs) {
        case 0: r[rt] = gte_read_data(c, (uint8_t)rd); break;           /* mfc2 */
        case 2: r[rt] = gte_read_ctrl(c, (uint8_t)rd); break;           /* cfc2 */
        case 4: gte_write_data(c, (uint8_t)rd, r[rt]); break;           /* mtc2 */
        case 6: gte_write_ctrl(c, (uint8_t)rd, r[rt]); break;           /* ctc2 */
        default: goto ruim;
        }
        break;
    default: goto ruim;
    }
    r[0] = 0u;
    return;
ruim:
    fprintf(stderr, "psyq_test: instrução %08X em %08X fora do interpretador\n", w, pc);
    falhou = 1;
}

/* devolve 1 e o destino em *alvo se w é desvio tomado; 2 se não tomado */
static int desvio(const CPUState *c, uint32_t pc, uint32_t w, uint32_t *alvo)
{
    uint32_t op = w >> 26, rs = (w >> 21) & 31u, rt = (w >> 16) & 31u;
    int32_t a = (int32_t)c->gpr[rs], b = (int32_t)c->gpr[rt];
    uint32_t br = pc + 4u + ((uint32_t)(int32_t)(int16_t)(w & 0xFFFFu) << 2);
    int t;
    switch (op) {
    case 0x00: if ((w & 63u) != 8u) return 0; *alvo = c->gpr[rs]; return 1;    /* jr */
    case 0x01: if (rt > 1u) return 0; t = rt ? a >= 0 : a < 0; break;          /* bgez/bltz */
    case 0x02: *alvo = ((pc + 4u) & 0xF0000000u) | ((w & 0x3FFFFFFu) << 2); return 1;   /* j */
    case 0x04: t = a == b; break;
    case 0x05: t = a != b; break;
    case 0x06: t = a <= 0; break;
    case 0x07: t = a > 0; break;
    default: return 0;
    }
    *alvo = br;
    return t ? 1 : 2;
}

/* 0.61.0: instruções da original que já rodaram em algum sorteio (um "ok" sem cobertura inteira não prova o desvio
 * que nunca foi tomado). Índice: palavra a partir do começo da função. */
#define MAX_PAL 1024u
static uint8_t rodou[MAX_PAL];
static uint32_t cob_ini;
static void marca(uint32_t pc) { uint32_t k = (pc - cob_ini) / 4u; if (pc >= cob_ini && k < MAX_PAL) rodou[k] = 1; }

static void original(CPUState *c, uint32_t ini)
{
    uint32_t pc = ini, passos = 0;
    c->gpr[31] = VOLTA;
    while (pc != VOLTA && !falhou) {
        uint32_t w = ps2_fast_read_word(pc), alvo;
        int d = desvio(c, pc, w, &alvo);
        marca(pc);
        if (d) marca(pc + 4u);
        if (d) {
            um(c, pc + 4u, ps2_fast_read_word(pc + 4u));     /* delay slot */
            pc = d == 1 ? alvo : pc + 8u;
        } else {
            um(c, pc, w);
            pc += 4u;
        }
        if (++passos > 50000000u) { fprintf(stderr, "psyq_test: %08X não voltou\n", ini); falhou = 1; }
    }
    c->pc = pc;
}

/* Tamanho em palavras: até o "jr ra" (+ slot) depois do qual nenhum desvio da própria função aponta. */
static uint32_t tamanho(uint32_t ini)
{
    uint32_t k, longe = 0;
    for (k = 0; k + 1u < MAX_PAL; k++) {
        uint32_t w = ps2_fast_read_word(ini + 4u * k), op = w >> 26;
        if (op == 1u || (op >= 4u && op <= 7u)) {
            uint32_t alvo = k + 1u + (uint32_t)(int32_t)(int16_t)(w & 0xFFFFu);
            if (alvo < MAX_PAL && alvo > longe) longe = alvo;
        } else if (op == 2u) {
            uint32_t alvo = ((w & 0x3FFFFFFu) - ((ini & 0xFFFFFFFu) >> 2));
            if (alvo < MAX_PAL && alvo > longe) longe = alvo;
        } else if (w == 0x03E00008u && k >= longe) return k + 2u;
    }
    return MAX_PAL;
}

/* Entradas por função (0.61.0). Antes do ':' os registradores a0..a3; depois, as palavras da pilha (sp + 16...).
 *   p ponteiro alinhado  q ponteiro qualquer  r RECT (campos pequenos, às vezes 0 ou 256)  R r ou nulo  l primitiva de
 *   tamanho pequeno      i 32 bits quaisquer  h número pequeno com sinal  b 0 ou não  c caractere  n contagem
 *   u fator de escala de 16 bits, às vezes 4096 (1,0)
 *   0.65.0: a de 0 a 4095 (ângulo)  k contagem de 1 a 16  m contagem de 0 a 39  o q ou nulo  M matriz com linhas da identidade
 *   e RECT de lados 0 a 7  A a, às vezes negativo  f dez meias palavras, metade delas zero
 *   z 32 bits de qualquer grandeza (de 0 a 32 bits usados, com sinal) */
static const struct { const char *nome, *args; } entradas[] = {
#include "psyq_entradas.h"
};

static const char *args_de(const char *nome)
{
    unsigned i;
    for (i = 0; i < sizeof entradas / sizeof entradas[0]; i++) if (!strcmp(entradas[i].nome, nome)) return entradas[i].args;
    return NULL;
}

/* ---- estado ---- */
static uint8_t ram_ini[PS2_RAM_SIZE], spad_ini[0x400], ram_a[PS2_RAM_SIZE], spad_a[0x400];

static void texto(uint32_t a, uint32_t max, const uint8_t *base, uint32_t nbase)
{
    uint32_t n = sorteio() % max, i;
    for (i = 0; i < n; i++) {
        uint8_t ch = (base && i < nbase && (sorteio() & 3u)) ? base[i] : (uint8_t)(sorteio() % 6u ? 0x41u + sorteio() % 4u : sorteio());
        ps2_fast_write_byte(a + i, ch ? ch : 0x42u);
    }
    ps2_fast_write_byte(a + n, 0u);
}

static uint32_t ponteiro(void)
{
    uint32_t r = sorteio() % 40u;
    if (r == 0u) return 0u;                                   /* nulo */
    if (r == 1u) return 0x1F800000u + (sorteio() % 0x100u);   /* scratchpad (+ 0x300 no máximo: cabe nos 1 KB) */
    if (r == 2u) return 0x001C0000u + (sorteio() % 0x8000u);  /* KUSEG */
    return AREA + (sorteio() % 0x8000u);
}

static uint32_t argumento(char tipo, unsigned k)
{
    uint32_t a = AREA + 0x800u * k + 4u * (sorteio() % 0x80u);
    switch (tipo) {
    case 'q': return a + (sorteio() & 3u);
    case 'R': if (sorteio() % 6u == 0u) return 0u;   /* fall through */
    case 'r': {
        unsigned j;
        for (j = 0; j < 4u; j++) ps2_fast_write_half(a + 2u * j, (uint16_t)(sorteio() % 5u ? sorteio() % 0x500u - 0x80u : sorteio() & 0x100u));
        return a;
    }
    case 'l': ps2_fast_write_byte(a + 3u, (uint8_t)(sorteio() % 12u)); return a;
    case 'i': return sorteio();
    case 'h': {     /* 0.64.0: um em cada quatro cai em volta dos limites da tela (0, 512, 1024) */
        uint32_t x = sorteio();
        return x & 3u ? sorteio() % 0x1000u - 0x800u : ((x >> 2) % 3u) * 512u + (x >> 8) % 4u - 1u;
    }
    case 'b': return sorteio() & 1u ? sorteio() : 0u;
    case 'c': return sorteio() % 0x100u;
    case 'n': return sorteio() % 0x28u - 4u;
    case 'a': case 'A': {       /* um em cada quatro junto das trocas de quadrante */
        uint32_t x = sorteio(), g = (x & 3u ? x >> 4 : ((x >> 4) % 4u) * 1024u + (x >> 8) % 3u - 1u) & 0xFFFu;
        return tipo == 'A' && sorteio() & 1u ? 0u - g : g;
    }
    case 'e': case 'f': {
        unsigned j;
        for (j = 0; j < 10u; j++) ps2_fast_write_half(a + 2u * j, (uint16_t)(tipo == 'e' ? sorteio() % 8u : sorteio() & 1u ? sorteio() : 0u));
        return a;
    }
    case 'z': { uint32_t x = sorteio(), n = sorteio() % 33u; x = n ? x >> (32u - n) : 0u; return sorteio() & 1u ? x : 0u - x; }
    case 'k': return 1u + sorteio() % 16u;
    case 'm': return sorteio() % 0x28u;
    case 'o': return sorteio() % 4u ? a + (sorteio() & 3u) : 0u;
    case 'M': {
        unsigned j;
        for (j = 0; j < 9u; j++) ps2_fast_write_half(a + 2u * j, (uint16_t)(sorteio() % 0x2000u - 0x1000u));
        for (j = 0; j < 9u; j++) if (sorteio() % 5u) ps2_fast_write_half(a + 2u * j, j % 4u ? 0u : 4096u);
        return a;
    }
    case 'u': return sorteio() % 3u ? sorteio() : (sorteio() & 0xFFFF0000u) | 4096u;
    default:  return a;
    }
}

/* Com tudo sorteado em 32 bits a GTE satura quase sempre, e trocar um operando não muda o resultado. Metade dos
 * sorteios usa números pequenos (como os de um jogo) nas matrizes, nas cores e no que os ponteiros apontam. */
static uint32_t pequeno(void) { return sorteio() % 0x1000u - 0x800u; }
static uint32_t par_pequeno(void) { uint32_t x = pequeno(); return (x & 0xFFFFu) | (pequeno() << 16); }

static void numeros_pequenos(CPUState *c)
{
    unsigned i, k, palavra = sorteio() & 1u;
    for (i = 0; i <= 20u; i++) if (i % 8u < 5u) gte_write_ctrl(c, (uint8_t)i, par_pequeno());
    for (i = 5; i <= 23u; i++) if (i % 8u >= 5u) gte_write_ctrl(c, (uint8_t)i, pequeno());
    if (sorteio() & 1u) {       /* 0.65.0: câmera de jogo (centro da tela, distância, profundidade), para haver triângulo de frente */
        gte_write_ctrl(c, 24, (sorteio() % 512u) << 16);
        gte_write_ctrl(c, 25, (sorteio() % 256u) << 16);
        gte_write_ctrl(c, 26, 200u + sorteio() % 800u);
        gte_write_ctrl(c, 7, 2000u + sorteio() % 8000u);
    }
    for (i = 0; i < 6u; i++) gte_write_data(c, (uint8_t)i, i & 1u ? pequeno() : par_pequeno());
    for (i = 8; i < 12u; i++) gte_write_data(c, (uint8_t)i, pequeno());
    for (k = 4; k < 8u; k++)
        if ((c->gpr[k] >> 16) == (AREA >> 16))
            for (i = 0; i < 8u; i++) ps2_fast_write_word((c->gpr[k] & ~3u) + 4u * i, palavra ? pequeno() : par_pequeno());
}

static void sortear(CPUState *c, const char *nome)
{
    unsigned i;
    const char *args = args_de(nome);
    for (i = 0; i < 0x10000u; i += 4u) ps2_fast_write_word(AREA + i, sorteio());
    for (i = 0; i < 0x400u; i += 4u) ps2_fast_write_word(0x1F800000u + i, sorteio());
    for (i = 1; i < 32u; i++) c->gpr[i] = sorteio();
    c->gpr[29] = 0x801FFF00u;
    for (i = 0; i < 0x100u; i += 4u) ps2_fast_write_word(c->gpr[29] - 0x100u + i, sorteio());     /* 0.65.0: lixo na pilha livre */
    for (i = 0; i < 32u; i++) { gte_write_data(c, (uint8_t)i, sorteio()); gte_write_ctrl(c, (uint8_t)i, sorteio()); }
    if (args) {
        const char *d = strchr(args, ':');
        unsigned nreg;
        for (i = 0; i < 4u && args[i] && args[i] != ':'; i++) c->gpr[4 + i] = argumento(args[i], i);
        nreg = i;
        if (!strcmp(args, "qqn")) {     /* 0.63.0, cópias (bcopy, memmove): nulo, sobreposição dos dois lados, scratchpad */
            unsigned caso = sorteio() % 8u;
            if (caso < 2u) c->gpr[4 + caso] = 0u;
            else if (caso < 5u) c->gpr[5] = c->gpr[4] + sorteio() % 64u - 32u;
            else if (caso == 5u) c->gpr[4 + (sorteio() & 1u)] = 0x1F800000u + sorteio() % 0x100u;
        }
        if (nreg > 1u && args[1] == 'p' && sorteio() % 6u == 0u) {     /* saída em cima de uma entrada (uso comum: m = m x n) */
            unsigned de = sorteio() % 4u, para = 1u + sorteio() % 3u;
            if (de < nreg && para < nreg && args[de] == 'p' && args[para] == 'p') c->gpr[4 + para] = c->gpr[4 + de];
        }
        if (!strpbrk(args, "rRlMef") && sorteio() & 1u) numeros_pequenos(c);
        for (i = 0; d && d[1 + i]; i++) ps2_fast_write_word(c->gpr[29] + 16u + 4u * i, argumento(d[1 + i], 4u + i));
        return;
    }
    c->gpr[4] = ponteiro(); c->gpr[5] = ponteiro(); c->gpr[6] = ponteiro(); c->gpr[7] = ponteiro();
    if (!strcmp(nome, "memset") || !strcmp(nome, "memcpy") || !strcmp(nome, "bzero")) {
        uint32_t n = sorteio() % 9u == 0u ? sorteio() : sorteio() % 0x300u;   /* às vezes <= 0 */
        if (sorteio() % 8u == 0u) n = 0u - (sorteio() % 4u);
        if (!strcmp(nome, "bzero")) c->gpr[5] = n > 0x8000u && (int32_t)n > 0 ? n % 0x300u : n;
        else c->gpr[6] = n > 0x8000u && (int32_t)n > 0 ? n % 0x300u : n;
        if (!strcmp(nome, "memset")) c->gpr[5] = sorteio();
        if (!strcmp(nome, "memcpy") && sorteio() % 3u == 0u && (c->gpr[4] >> 20) == 0x801u)  /* sobreposição */
            c->gpr[5] = c->gpr[4] + (sorteio() % 64u) - 32u;
    } else if (!strncmp(nome, "str", 3)) {
        uint8_t base[64];
        for (i = 0; i < 64u; i++) base[i] = (uint8_t)(0x41u + sorteio() % 3u);
        if (c->gpr[4]) texto(c->gpr[4], 64u, base, 64u);
        if (c->gpr[5] && c->gpr[5] != c->gpr[4]) texto(c->gpr[5], 64u, base, 64u);
        if (sorteio() % 6u == 0u) c->gpr[5] = c->gpr[4];
        if (!strcmp(nome, "strcpy") && c->gpr[4] && c->gpr[5]) c->gpr[4] = AREA + 0x9000u + sorteio() % 0x100u;
        c->gpr[6] = sorteio() % 5u == 0u ? sorteio() : sorteio() % 80u - 8u;
    } else if (!strncmp(nome, "Get", 3)) {
        for (i = 4; i < 8u; i++) c->gpr[i] = sorteio() % 3u ? sorteio() % 0x800u : sorteio();
    } else if (!strcmp(nome, "ClearOTag")) {
        c->gpr[4] = (AREA + (sorteio() % 0x4000u)) & ~3u;
        c->gpr[5] = 1u + sorteio() % 0x800u;
    } else {   /* GTE e primitivas: ponteiros válidos e alinhados */
        c->gpr[4] = (AREA + (sorteio() % 0x4000u)) & ~3u;
        c->gpr[5] = (AREA + 0x4000u + (sorteio() % 0x1000u)) & ~3u;
        c->gpr[6] = (AREA + 0x5000u + (sorteio() % 0x1000u)) & ~3u;
        c->gpr[7] = (AREA + 0x6000u + (sorteio() % 0x1000u)) & ~3u;
        if (!strcmp(nome, "SetGeomOffset") || !strcmp(nome, "NormalClip") || !strcmp(nome, "SetBackColor") || !strcmp(nome, "SetFarColor"))
            for (i = 4; i < 8u; i++) c->gpr[i] = sorteio();
        if (!strcmp(nome, "SetSemiTrans") || !strcmp(nome, "SetShadeTex")) c->gpr[5] = sorteio() & 1u ? 0u : sorteio();
    }
}

int main(int argc, char **argv)
{
    FILE *f;
    static uint8_t exe[0x200000];
    size_t n;
    uint32_t taddr, tsize;
    char linha[256];
    unsigned ligadas = 0, erros = 0;

    if (argc < 3) { fprintf(stderr, "uso: psyq_test <EXE> <psyq.txt>\n"); return 2; }
    f = fopen(argv[2], "r");
    if (!f) { printf("psyq_test: sem %s (nenhuma função Psy-Q ligada): OK\n", argv[2]); return 0; }
    {
        FILE *e = fopen(argv[1], "rb");
        if (!e) { fprintf(stderr, "psyq_test: sem o EXE %s\n", argv[1]); return 1; }
        n = fread(exe, 1, sizeof exe, e);
        fclose(e);
    }
    if (n < 0x800u || memcmp(exe, "PS-X EXE", 8)) { fprintf(stderr, "psyq_test: %s não é PS-X EXE\n", argv[1]); return 1; }
    memcpy(&taddr, exe + 0x18, 4); memcpy(&tsize, exe + 0x1C, 4);
    if (tsize > n - 0x800u) tsize = (uint32_t)(n - 0x800u);

    while (fgets(linha, sizeof linha, f)) {
        char nome[64];
        unsigned end, k, t;
        const Ps2Psyq *p = NULL;
        char *h = strchr(linha, '#');
        if (h) *h = 0;
        if (sscanf(linha, "%x %63s", &end, nome) != 2) continue;
        for (k = 0; k < ps2_psyq_n; k++) if (!strcmp(ps2_psyq_tabela[k].nome, nome)) p = &ps2_psyq_tabela[k];
        if (!p) { fprintf(stderr, "psyq_test: %s não existe em psyq.c\n", nome); erros++; continue; }
        ligadas++;
        memset(rodou, 0, sizeof rodou);
        cob_ini = end;
        n_fixas = 0;
        for (t = 0; t < 400u; t++) {
            CPUState a, b, ini;
            unsigned i, dif = 0;
            memset(g_ps1_ram, 0, PS2_RAM_SIZE);
            memcpy(&g_ps1_ram[taddr & PS2_RAM_MASK], exe + 0x800, tsize);
            memset(&ini, 0, sizeof ini);
            sortear(&ini, nome);
            if (args_de(nome) && t & 1u)        /* só nas funções com linha em psyq_entradas.h */
                for (i = 0; i < n_fixas; i++) ps2_fast_write_word(0x80000000u | fixas[i], sorteio());
            ini.gpr[31] = VOLTA;
            memcpy(ram_ini, g_ps1_ram, PS2_RAM_SIZE);
            memcpy(spad_ini, g_ps2_scratchpad, sizeof spad_ini);
            a = ini;                                   /* original */
            original(&a, end);
            if (falhou) { erros++; break; }
            memcpy(ram_a, g_ps1_ram, PS2_RAM_SIZE);
            memcpy(spad_a, g_ps2_scratchpad, sizeof spad_a);
            memcpy(g_ps1_ram, ram_ini, PS2_RAM_SIZE);  /* mesmo estado, agora a nativa */
            memcpy(g_ps2_scratchpad, spad_ini, sizeof spad_ini);
            b = ini;
            b.pc = 0u;
            ps2_psyq_ende = end;
            if (!p->fn(&b)) { fprintf(stderr, "psyq_test: %s devolveu 0\n", nome); dif++; }
            if (b.pc != a.pc) { fprintf(stderr, "psyq_test: %s pc %08X / %08X\n", nome, b.pc, a.pc); dif++; }
            for (i = 0; i < 32u; i++)
                if (!(p->livres >> i & 1u) && a.gpr[i] != b.gpr[i]) {
                    fprintf(stderr, "psyq_test: %s $%u original %08X nativa %08X (a0=%08X a1=%08X a2=%08X a3=%08X)\n",
                            nome, i, a.gpr[i], b.gpr[i], ini.gpr[4], ini.gpr[5], ini.gpr[6], ini.gpr[7]);
                    dif++;
                }
            if (memcmp(a.gte_data, b.gte_data, sizeof a.gte_data) || memcmp(a.gte_ctrl, b.gte_ctrl, sizeof a.gte_ctrl)) {
                fprintf(stderr, "psyq_test: %s GTE diferente\n", nome); dif++;
            }
            if (memcmp(ram_a, g_ps1_ram, PS2_RAM_SIZE) || memcmp(spad_a, g_ps2_scratchpad, sizeof spad_a)) {
                for (i = 0; i < PS2_RAM_SIZE && ram_a[i] == g_ps1_ram[i]; i++) ;
                fprintf(stderr, "psyq_test: %s memória diferente (RAM +%06X; a0=%08X a1=%08X a2=%08X)\n",
                        nome, i, ini.gpr[4], ini.gpr[5], ini.gpr[6]);
                dif++;
            }
            if (dif) { erros++; break; }
        }
        printf("psyq_test: %-15s %08X %s (%u sorteios)\n", nome, end, t == 400u ? "ok" : "FALHOU", t);
        if (t == 400u) {
            uint32_t tam = tamanho(end), fora = 0;
            for (k = 0; k < tam; k++) if (!rodou[k] && ps2_fast_read_word(end + 4u * k)) fora++;
            if (fora) printf("psyq_test: %-15s aviso: %u de %u instruções nunca rodaram\n", nome, fora, tam);
        }
    }
    fclose(f);
    if (erros) { printf("psyq_test: %u erro(s)\n", erros); return 1; }
    printf("psyq_test: %u funções Psy-Q nativas iguais às originais: OK\n", ligadas);
    return 0;
}
