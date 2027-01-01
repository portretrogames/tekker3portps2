/*
 * nativo_test.c — confere no PC as rotinas que o nativo.py traduziu contra o código original do jogo, com
 * milhares de estados sorteados (kit 0.57.0). Licença: MIT.
 *
 * Quem monta e roda é ps1/ferramentas/nativo_teste.py (gera o nativo.c e a tabela das rotinas).
 *   nativo_test <executável PS-X EXE> <casos por rotina> [semente]
 *
 * Cada caso sorteia registradores, GTE e memória, roda a ORIGINAL num interpretador MIPS daqui e anota tudo o
 * que ela fez: cada leitura e escrita (endereço, tamanho, valor), na ordem, e cada chamada para fora com os
 * registradores daquele momento. Depois roda a NATIVA, que recebe as mesmas leituras: a primeira diferença
 * para o caso e diz em que instrução do jogo foi. No fim confere registradores, HI/LO, COP0, GTE e o destino.
 *
 * O que faz o sorteio achar erro (a ideia é do ps2-port-engine, de danielgomesvieira2000, MIT; o código não):
 *   - boa parte dos valores é pequena (0 a 8) ou sai das constantes da própria rotina: com números quaisquer
 *     um "if (estado == 5)" nunca é verdadeiro e o erro passa;
 *   - o caso que chega a uma instrução nova é guardado, e os seguintes são variações dele.
 * A memória inteira é válida: endereço nunca escrito devolve um valor sorteado (ou o do executável), então
 * ponteiro sorteado não derruba o teste.
 *
 * NÃO confere: tempo, interrupção no meio da rotina, o ps1/janela.h de verdade (aqui trocado) e se a rotina
 * só usa RAM e scratchpad (o que o janela.h exige). O código é compilado para o PC, não para o EE.
 */
#include <setjmp.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <unistd.h>
#include "ram.h"
#include "nativo_test.h"

extern uint32_t gte_read_data(CPUState *cpu, uint8_t reg);
extern uint32_t gte_read_ctrl(CPUState *cpu, uint8_t reg);
extern void gte_write_data(CPUState *cpu, uint8_t reg, uint32_t val);
extern void gte_write_ctrl(CPUState *cpu, uint8_t reg, uint32_t val);
extern void gte_execute(CPUState *cpu, uint32_t cmd);
int ps2_nat_regiao(CPUState *cpu, uint32_t alvo);

#define VOLTA       0x8000DEA0u    /* ra do começo: chegar aqui = a rotina acabou */
#define MAX_ACESSOS 6000u
#define MAX_FORA    24u
#define MAX_PASSOS  120000u

/* ---- sorteio: tudo sai de (camadas de sementes, chave); a mesma chave dá sempre o mesmo valor ---- */
#define CAMADAS 8u
typedef struct { uint64_t s[CAMADAS]; unsigned n; } Receita;
static Receita rec;

static uint64_t mistura(uint64_t x)
{
    x += 0x9E3779B97F4A7C15ull;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
    return x ^ (x >> 31);
}
/* a camada mais nova só troca 1 valor em 16: variação do caso guardado */
static uint64_t sorte(uint64_t chave)
{
    unsigned i;
    for (i = rec.n - 1u; i > 0u; i--) {
        uint64_t h = mistura(rec.s[i] ^ mistura(chave));
        if ((h & 15u) == 0u) return mistura(h);
    }
    return mistura(rec.s[0] ^ mistura(chave));
}

static uint32_t constantes[4096];
static unsigned n_constantes;
static const NtRotina *atual;
static uint32_t exe_ini, exe_tam;
static const uint8_t *exe_dados;

static uint32_t endereco_do_codigo(uint64_t h)
{
    const NtFaixa *f = &atual->faixas[(h >> 8) % atual->n];
    if (atual->n_entradas && (h & 0x70u)) return atual->entradas[(h >> 16) % atual->n_entradas];
    return f->ini + (uint32_t)((h >> 16) % ((f->fim - f->ini) / 4u + 1u)) * 4u;
}

static uint32_t valor(uint64_t chave)
{
    uint64_t h = sorte(chave);
    uint32_t v = (uint32_t)(h >> 32);
    switch (h & 15u) {
    case 0: case 1: case 2: return v % 9u;
    case 3: return 0u - (v % 9u);
    case 4: case 5: return n_constantes ? constantes[v % n_constantes] + (uint32_t)((h >> 8) % 3u) - 1u : v % 64u;
    case 6: return (uint32_t)(int32_t)(int16_t)v;
    case 7: return v % 1024u;
    case 8: return v;
    case 9: return (v & 0x0FFF0FFFu) ^ ((h >> 8) & 1u ? 0xF0000000u : 0u);      /* duas metades pequenas */
    case 10: case 11: return 0x80100000u + (v % 0x3C000u) * 4u;
    case 12: return 0x80100000u + v % 0xF0000u;                                  /* sem alinhar */
    case 13: return 0x1F800000u + (v % 0x100u) * 4u;
    case 14: return exe_ini + (v % (exe_tam / 4u)) * 4u;
    default: return endereco_do_codigo(h);
    }
}

/* ---- memória do PS1: só o que o caso tocou (tabela por hash, zerada pela marca do caso) ---- */
#define NMEM 32768u
static struct { uint32_t a, v, marca; } mem[NMEM];
static uint32_t marca_caso;

static uint32_t *palavra(uint32_t a)
{
    uint32_t f = a & 0x1FFFFFFCu, i = (uint32_t)(mistura(f) % NMEM);
    while (mem[i].marca == marca_caso && mem[i].a != f) i = (i + 1u) % NMEM;
    if (mem[i].marca != marca_caso) {
        uint32_t o = f - (exe_ini & 0x1FFFFFFFu);
        unsigned troca = (unsigned)(rec.s[0] & 3u);     /* por caso: executável intacto, 1/4, 1/2 ou tudo sorteado */
        mem[i].marca = marca_caso; mem[i].a = f;
        if (o < exe_tam && (sorte(0x5000000000ull + f) & 3u) >= (troca == 3u ? 4u : troca))
            memcpy(&mem[i].v, exe_dados + o, 4);
        else
        {
            /* em metade dos casos, 1/2 ou 3/4 da memória é número de 0 a 8: rotina que lê vários contadores em
             * seguida (Tekken 3, 80036CAC) quase nunca passava do segundo laço com os valores de valor() */
            uint64_t h = sorte(0x6000000000ull + f);
            if ((h & 3u) < ((rec.s[0] >> 2) & 3u) && ((rec.s[0] >> 2) & 3u) >= 2u) mem[i].v = (uint32_t)(h >> 32) % 9u;
            else mem[i].v = valor(0x1000000000ull + f);
        }
    }
    return &mem[i].v;
}

/* ---- o que a original fez ---- */
typedef struct { uint8_t tipo; uint32_t a, v, pc; } Acesso;
static Acesso ac[MAX_ACESSOS];
static struct { CPUState cpu; uint32_t alvo; unsigned n_ac; } fora[MAX_FORA];
static unsigned n_ac, n_fora, i_ac, i_fora;
static int conferindo;                                  /* 0 = original anotando, 1 = nativa conferindo */
static uint32_t pc_orig;
static jmp_buf sair;
enum { S_LIMITE = 1, S_ERRO, S_TEMPO };
static char erro[512];

static uint32_t filtro(unsigned tam) { return tam == 4u ? 0xFFFFFFFFu : tam == 2u ? 0xFFFFu : 0xFFu; }

uint32_t nt_mem(unsigned tipo, uint32_t a, uint32_t v)
{
    unsigned tam = tipo & 15u;
    uint32_t f = filtro(tam);
    v &= f;
    if (!conferindo) {
        uint32_t *p = palavra(a), d = (a & 3u & ~(tam - 1u)) * 8u;
        if (n_ac == MAX_ACESSOS) longjmp(sair, S_LIMITE);
        if (tipo & 16u) *p = (*p & ~(f << d)) | (v << d);
        else v = (*p >> d) & f;
        ac[n_ac].tipo = (uint8_t)tipo; ac[n_ac].a = a; ac[n_ac].v = v; ac[n_ac].pc = pc_orig;
        n_ac++;
        return v;
    }
    if (i_ac == MAX_ACESSOS) longjmp(sair, S_LIMITE);
    if (i_ac == n_ac || (i_fora < n_fora && fora[i_fora].n_ac == i_ac) ||
        ac[i_ac].tipo != tipo || ac[i_ac].a != a || ((tipo & 16u) && ac[i_ac].v != v)) {
        int n = snprintf(erro, sizeof erro, "acesso %u: a nativa %s %u bytes em %08X (valor %08X); a original ",
                         i_ac, tipo & 16u ? "gravou" : "leu", tam, a, v);
        if (i_ac == n_ac || (i_fora < n_fora && fora[i_fora].n_ac == i_ac))
            snprintf(erro + n, sizeof erro - (size_t)n, "não tinha mais acesso aqui");
        else
            snprintf(erro + n, sizeof erro - (size_t)n, "%s %u bytes em %08X (valor %08X), instrução %08X",
                     ac[i_ac].tipo & 16u ? "gravou" : "leu", ac[i_ac].tipo & 15u, ac[i_ac].a, ac[i_ac].v, ac[i_ac].pc);
        longjmp(sair, S_ERRO);
    }
    return ac[i_ac++].v;
}

static int regs_diferentes(const CPUState *o, const CPUState *n, const char *onde)
{
    unsigned i;
    size_t k = 0;
    for (i = 0; i < 32u; i++)
        if (o->gpr[i] != n->gpr[i])
            { k += (size_t)snprintf(erro + k, sizeof erro - k, "%s: $%u original %08X nativa %08X", onde, i, o->gpr[i], n->gpr[i]); break; }
    if (!k && (o->hi != n->hi || o->lo != n->lo))
        k += (size_t)snprintf(erro + k, sizeof erro - k, "%s: HI/LO original %08X/%08X nativa %08X/%08X", onde, o->hi, o->lo, n->hi, n->lo);
    if (!k && memcmp(o->cop0, n->cop0, sizeof o->cop0)) k += (size_t)snprintf(erro + k, sizeof erro - k, "%s: COP0 diferente", onde);
    for (i = 0; !k && i < 32u; i++) {
        if (o->gte_data[i] != n->gte_data[i]) k += (size_t)snprintf(erro + k, sizeof erro - k, "%s: GTE dado %u original %08X nativa %08X", onde, i, o->gte_data[i], n->gte_data[i]);
        else if (o->gte_ctrl[i] != n->gte_ctrl[i]) k += (size_t)snprintf(erro + k, sizeof erro - k, "%s: GTE controle %u original %08X nativa %08X", onde, i, o->gte_ctrl[i], n->gte_ctrl[i]);
    }
    return k != 0;
}

/* Rotina que não está na lista (BIOS, código recompilado...): muda os registradores de um jeito sorteado, igual
 * nas duas rodadas, e volta para o ra (às vezes para outro lugar, como um setjmp ou uma troca de contexto). */
static void chamada_fora(CPUState *c, uint32_t alvo)
{
    static const uint8_t livres[] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 24, 25 };
    unsigned i, n;
    uint64_t h;
    if (!conferindo) {
        if (n_fora == MAX_FORA) longjmp(sair, S_LIMITE);
        n = n_fora++;
        fora[n].cpu = *c; fora[n].alvo = alvo; fora[n].n_ac = n_ac;
    } else {
        char onde[96];
        if (i_fora == MAX_FORA) longjmp(sair, S_LIMITE);
        n = i_fora++;
        if (n == n_fora || fora[n].n_ac != i_ac || fora[n].alvo != alvo) {
            if (n == n_fora) snprintf(erro, sizeof erro, "a nativa chamou %08X e a original não chamou mais ninguém", alvo);
            else snprintf(erro, sizeof erro, "chamada %u: a nativa foi para %08X depois de %u acessos; a original para %08X depois de %u", n, alvo, i_ac, fora[n].alvo, fora[n].n_ac);
            longjmp(sair, S_ERRO);
        }
        snprintf(onde, sizeof onde, "na chamada %u, para %08X", n, alvo);
        if (regs_diferentes(&fora[n].cpu, c, onde)) longjmp(sair, S_ERRO);
    }
    for (i = 0; i < sizeof livres; i++) c->gpr[livres[i]] = valor(0x2000000000ull + n * 64u + livres[i]);
    h = sorte(0x3000000000ull + n);
    if ((h & 7u) == 0u) c->gpr[16u + (h >> 8) % 15u] = valor(0x2100000000ull + n);   /* s0 a fp */
    c->hi = valor(0x2200000000ull + n); c->lo = valor(0x2300000000ull + n);
    c->pc = (h & 0xF0u) == 0u ? endereco_do_codigo(h >> 8) : c->gpr[31];
}

/* ---- interpretador MIPS (R3000A), com atraso de carga (0.58.0): a instrução seguinte ainda lê o valor velho ---- */
static const uint32_t *codigo_em(uint32_t pc)
{
    unsigned r, i;
    if (pc & 3u) return NULL;
    for (i = 0; i < atual->n; i++)
        if (pc >= atual->faixas[i].ini && pc <= atual->faixas[i].fim) return &atual->faixas[i].cod[(pc - atual->faixas[i].ini) / 4u];
    if (!atual->fn)                                    /* região: as outras regiões também rodam (chamada direta) */
        for (r = 0; r < nt_n; r++)
            for (i = 0; !nt_rotinas[r].fn && i < nt_rotinas[r].n; i++)
                if (pc >= nt_rotinas[r].faixas[i].ini && pc <= nt_rotinas[r].faixas[i].fim)
                    return &nt_rotinas[r].faixas[i].cod[(pc - nt_rotinas[r].faixas[i].ini) / 4u];
    return NULL;
}

static int e_desvio(uint32_t w)
{
    uint32_t op = w >> 26, fn = w & 63u;
    return op == 0u ? fn == 8u || fn == 9u : op >= 1u && op <= 7u;
}

/* o nativo.py sabe traduzir esta palavra? (as outras ficam com o código recompilado) */
static int conhecida(uint32_t w)
{
    uint32_t op = w >> 26, fn = w & 63u, rs = (w >> 21) & 31u, rt = (w >> 16) & 31u;
    static const uint8_t spec[64] = { [0] = 1, [2] = 1, [3] = 1, [4] = 1, [6] = 1, [7] = 1, [8] = 1, [9] = 1, [0x10] = 1, [0x11] = 1,
        [0x12] = 1, [0x13] = 1, [0x18] = 1, [0x19] = 1, [0x1A] = 1, [0x1B] = 1, [0x20] = 1, [0x21] = 1, [0x22] = 1, [0x23] = 1,
        [0x24] = 1, [0x25] = 1, [0x26] = 1, [0x27] = 1, [0x2A] = 1, [0x2B] = 1 };
    static const uint8_t ops[64] = { [2] = 1, [3] = 1, [4] = 1, [5] = 1, [6] = 1, [7] = 1, [8] = 1, [9] = 1, [10] = 1, [11] = 1, [12] = 1,
        [13] = 1, [14] = 1, [15] = 1, [0x20] = 1, [0x21] = 1, [0x22] = 1, [0x23] = 1, [0x24] = 1, [0x25] = 1, [0x26] = 1, [0x28] = 1,
        [0x29] = 1, [0x2A] = 1, [0x2B] = 1, [0x2E] = 1, [0x32] = 1, [0x3A] = 1 };
    if (op == 0u) return spec[fn];
    if (op == 1u) return rt <= 1u;
    if (op == 0x10u) return rs == 0u || rs == 4u;
    if (op == 0x12u) return (rs & 0x10u) || rs == 0u || rs == 2u || rs == 4u || rs == 6u;
    return ops[op];
}

/* registrador que chega por carga (com atraso no PS1), 0 = nenhum */
static uint32_t carrega(uint32_t w)
{
    uint32_t op = w >> 26, rs = (w >> 21) & 31u;
    if (op == 0x20u || op == 0x21u || op == 0x23u || op == 0x24u || op == 0x25u) return (w >> 16) & 31u;
    if ((op == 0x10u && rs == 0u) || (op == 0x12u && (rs == 0u || rs == 2u))) return (w >> 16) & 31u;
    return 0u;
}
static int le_registrador(uint32_t w, uint32_t r)
{
    uint32_t op = w >> 26, rs = (w >> 21) & 31u, rt = (w >> 16) & 31u, fn = w & 63u;
    if (op == 0u) {
        if (fn < 4u) return rt == r;                                    /* deslocamento fixo */
        if (fn == 0x10u || fn == 0x12u) return 0;
        if (fn == 8u || fn == 9u || fn == 0x11u || fn == 0x13u) return rs == r;
        return rs == r || rt == r;
    }
    if (op == 2u || op == 3u || op == 0xFu) return 0;
    if (op == 0x10u || op == 0x12u) return (rs == 4u || rs == 6u) && rt == r;
    if (op == 4u || op == 5u || op == 0x28u || op == 0x29u || op == 0x2Au || op == 0x2Bu || op == 0x2Eu) return rs == r || rt == r;
    return rs == r;                                                      /* LWL/LWR enxergam a carga: só a base conta */
}
static unsigned long executadas, devolvidas;             /* região: instruções da original; as que ela devolveu ao código recompilado */
static uint32_t carga_reg, carga_pc, carga_velho, avisos[64][2];
static unsigned n_avisos;
static void avisar(uint32_t pc)
{
    unsigned i;
    for (i = 0; i < n_avisos && avisos[i][0] != pc; i++) ;
    if (i == n_avisos && n_avisos < 64u) { avisos[n_avisos][0] = pc; avisos[n_avisos++][1] = carga_pc; }
}

static uint8_t *visto;                                   /* 1 byte por instrução da rotina em teste */
static unsigned novos;

/* registrador que a palavra escreve, 0 = nenhum */
static uint32_t escreve(uint32_t w)
{
    uint32_t op = w >> 26, fn = w & 63u;
    if (op == 0u) return fn == 8u || fn == 0x11u || fn == 0x13u || (fn >= 0x18u && fn <= 0x1Bu) ? 0u : (w >> 11) & 31u;
    if (op >= 8u && op <= 0xFu) return (w >> 16) & 31u;
    if (op == 0x22u || op == 0x26u) return (w >> 16) & 31u;
    return carrega(w);
}

static void um_novo(CPUState *c, uint32_t pc, uint32_t w);
static void um(CPUState *c, uint32_t pc, uint32_t w)
{
    uint32_t reg = carga_reg, antes = carga_velho, r2 = carrega(w), novo;
    int velho = reg && le_registrador(w, reg);
    if (velho) { novo = c->gpr[reg]; c->gpr[reg] = antes; }
    antes = r2 ? c->gpr[r2] : 0u;
    if (r2 && r2 == reg && !velho) antes = carga_velho;  /* duas cargas seguidas no mesmo registrador: a 1a se perde */
    um_novo(c, pc, w);
    if (velho && escreve(w) != reg) c->gpr[reg] = novo;
    carga_reg = r2; carga_velho = antes; carga_pc = pc;
}

static void um_novo(CPUState *c, uint32_t pc, uint32_t w)
{
    uint32_t op = w >> 26, rs = (w >> 21) & 31u, rt = (w >> 16) & 31u, rd = (w >> 11) & 31u, sh = (w >> 6) & 31u, fn = w & 63u;
    uint32_t zx = w & 0xFFFFu, sx = (uint32_t)(int32_t)(int16_t)zx, *r = c->gpr, end = r[rs] + sx;
    pc_orig = pc;
    if (!conferindo) {
        unsigned i, base = 0;
        for (i = 0; i < atual->n; base += (atual->faixas[i].fim - atual->faixas[i].ini) / 4u + 1u, i++)
            if (pc >= atual->faixas[i].ini && pc <= atual->faixas[i].fim) {
                uint8_t *p = &visto[base + (pc - atual->faixas[i].ini) / 4u];
                if (!*p) { *p = 1; novos++; }
            }
        if (carga_reg && le_registrador(w, carga_reg)) {
            avisar(pc);
        }
    }
    switch (op) {
    case 0x00:
        switch (fn) {
        case 0x00: r[rd] = r[rt] << sh; break;
        case 0x02: r[rd] = r[rt] >> sh; break;
        case 0x03: r[rd] = (uint32_t)((int32_t)r[rt] >> sh); break;
        case 0x04: r[rd] = r[rt] << (r[rs] & 31u); break;
        case 0x06: r[rd] = r[rt] >> (r[rs] & 31u); break;
        case 0x07: r[rd] = (uint32_t)((int32_t)r[rt] >> (r[rs] & 31u)); break;
        case 0x10: r[rd] = c->hi; break;
        case 0x11: c->hi = r[rs]; break;
        case 0x12: r[rd] = c->lo; break;
        case 0x13: c->lo = r[rs]; break;
        case 0x18: { int64_t m = (int64_t)(int32_t)r[rs] * (int64_t)(int32_t)r[rt]; c->lo = (uint32_t)m; c->hi = (uint32_t)((uint64_t)m >> 32); break; }
        case 0x19: { uint64_t m = (uint64_t)r[rs] * r[rt]; c->lo = (uint32_t)m; c->hi = (uint32_t)(m >> 32); break; }
        case 0x1A:
            if (r[rt] == 0u) { c->hi = r[rs]; c->lo = (int32_t)r[rs] < 0 ? 1u : 0xFFFFFFFFu; }
            else if (r[rs] == 0x80000000u && r[rt] == 0xFFFFFFFFu) { c->hi = 0u; c->lo = 0x80000000u; }
            else { c->lo = (uint32_t)((int32_t)r[rs] / (int32_t)r[rt]); c->hi = (uint32_t)((int32_t)r[rs] % (int32_t)r[rt]); }
            break;
        case 0x1B:
            if (r[rt] == 0u) { c->hi = r[rs]; c->lo = 0xFFFFFFFFu; }
            else { c->lo = r[rs] / r[rt]; c->hi = r[rs] % r[rt]; }
            break;
        case 0x20: case 0x21: r[rd] = r[rs] + r[rt]; break;
        case 0x22: case 0x23: r[rd] = r[rs] - r[rt]; break;
        case 0x24: r[rd] = r[rs] & r[rt]; break;
        case 0x25: r[rd] = r[rs] | r[rt]; break;
        case 0x26: r[rd] = r[rs] ^ r[rt]; break;
        case 0x27: r[rd] = ~(r[rs] | r[rt]); break;
        case 0x2A: r[rd] = (int32_t)r[rs] < (int32_t)r[rt]; break;
        case 0x2B: r[rd] = r[rs] < r[rt]; break;
        }
        break;
    case 0x08: case 0x09: r[rt] = end; break;
    case 0x0A: r[rt] = (int32_t)r[rs] < (int32_t)sx; break;
    case 0x0B: r[rt] = r[rs] < sx; break;
    case 0x0C: r[rt] = r[rs] & zx; break;
    case 0x0D: r[rt] = r[rs] | zx; break;
    case 0x0E: r[rt] = r[rs] ^ zx; break;
    case 0x0F: r[rt] = zx << 16; break;
    case 0x10: if (rs == 0u) r[rt] = c->cop0[rd]; else c->cop0[rd] = r[rt]; break;
    case 0x12:
        if (rs & 0x10u) gte_execute(c, w & 0x1FFFFFFu);
        else if (rs == 0u) r[rt] = gte_read_data(c, (uint8_t)rd);
        else if (rs == 2u) r[rt] = gte_read_ctrl(c, (uint8_t)rd);
        else if (rs == 4u) gte_write_data(c, (uint8_t)rd, r[rt]);
        else gte_write_ctrl(c, (uint8_t)rd, r[rt]);
        break;
    case 0x20: r[rt] = (uint32_t)(int32_t)(int8_t)nt_mem(1u, end, 0u); break;
    case 0x21: r[rt] = (uint32_t)(int32_t)(int16_t)nt_mem(2u, end, 0u); break;
    case 0x23: r[rt] = nt_mem(4u, end, 0u); break;
    case 0x24: r[rt] = nt_mem(1u, end, 0u); break;
    case 0x25: r[rt] = nt_mem(2u, end, 0u); break;
    case 0x28: (void)nt_mem(17u, end, r[rt]); break;
    case 0x29: (void)nt_mem(18u, end, r[rt]); break;
    case 0x2B: (void)nt_mem(20u, end, r[rt]); break;
    /* desalinhadas, pela tabela do psx-spx (byte a byte, para não repetir a conta do nativo.py) */
    case 0x22: if (rt) { uint32_t m = nt_mem(4u, end & ~3u, 0u); unsigned b = end & 3u, k;
        for (k = 0; k <= b; k++) { unsigned d = (3u - k) * 8u; r[rt] = (r[rt] & ~(0xFFu << d)) | (((m >> ((b - k) * 8u)) & 0xFFu) << d); } } break;
    case 0x26: if (rt) { uint32_t m = nt_mem(4u, end & ~3u, 0u); unsigned b = end & 3u, k;
        for (k = 0; k <= 3u - b; k++) r[rt] = (r[rt] & ~(0xFFu << (k * 8u))) | (((m >> ((b + k) * 8u)) & 0xFFu) << (k * 8u)); } break;
    case 0x2A: { uint32_t m = nt_mem(4u, end & ~3u, 0u); unsigned b = end & 3u, k;
        for (k = 0; k <= b; k++) { unsigned d = (b - k) * 8u; m = (m & ~(0xFFu << d)) | (((r[rt] >> ((3u - k) * 8u)) & 0xFFu) << d); }
        (void)nt_mem(20u, end & ~3u, m); break; }
    case 0x2E: { uint32_t m = nt_mem(4u, end & ~3u, 0u); unsigned b = end & 3u, k;
        for (k = 0; k <= 3u - b; k++) { unsigned d = (b + k) * 8u; m = (m & ~(0xFFu << d)) | (((r[rt] >> (k * 8u)) & 0xFFu) << d); }
        (void)nt_mem(20u, end & ~3u, m); break; }
    case 0x32: gte_write_data(c, (uint8_t)rt, nt_mem(4u, end, 0u)); break;
    case 0x3A: (void)nt_mem(20u, end, gte_read_data(c, (uint8_t)rt)); break;
    }
    r[0] = 0u;
}

/* uma instrução (com o slot, se for desvio). 0 = palavra que o nativo.py não traduz; *era_jr: foi jr/jalr */
static int passo(CPUState *c, int *era_jr)
{
    uint32_t pc = c->pc, w = *codigo_em(pc), op = w >> 26, rs = (w >> 21) & 31u, rt = (w >> 16) & 31u, rd = (w >> 11) & 31u;
    uint32_t a = c->gpr[rs], b = c->gpr[rt], alvo = pc + 4u + ((uint32_t)(int32_t)(int16_t)w << 2);
    const uint32_t *slot;
    int vai = 0;
    if (!conhecida(w)) return 0;
    if (!e_desvio(w)) {
        const uint32_t *antes = codigo_em(pc - 4u);
        um(c, pc, w);
        if (antes && e_desvio(*antes)) carga_reg = 0u;   /* caso que começou num slot: o jogo não passa por aqui assim */
        c->pc = pc + 4u;
        return 1;
    }
    if (carga_reg && le_registrador(w, carga_reg)) {     /* o desvio lê o valor velho */
        if (carga_reg == rs) a = carga_velho;
        if (carga_reg == rt) b = carga_velho;
    }
    slot = codigo_em(pc + 4u);
    if (!slot || !conhecida(*slot) || e_desvio(*slot)) return 0;
    if (!conferindo) {
        uint32_t r = carga_reg, de = carga_pc;
        um_novo(c, pc, 0u);                             /* só marca a instrução como vista */
        carga_reg = r; carga_pc = de;
        if (r && le_registrador(w, r)) {
            avisar(pc);
        }
    }
    carga_reg = 0u;
    switch (op) {
    case 0: vai = 1; alvo = a; *era_jr = 1; if ((w & 63u) == 9u && rd) c->gpr[rd] = pc + 8u; break;
    case 1: vai = rt ? (int32_t)a >= 0 : (int32_t)a < 0; break;
    case 2: case 3: vai = 1; alvo = ((pc + 4u) & 0xF0000000u) | ((w & 0x3FFFFFFu) << 2); if (op == 3u) c->gpr[31] = pc + 8u; break;
    case 4: vai = a == b; break;
    case 5: vai = a != b; break;
    case 6: vai = (int32_t)a <= 0; break;
    case 7: vai = (int32_t)a > 0; break;
    }
    um(c, pc + 4u, *slot);
    c->pc = vai ? alvo : pc + 8u;
    return 1;
}

/* ---- as duas rodadas ---- */
static int original(CPUState *c)                         /* 0 = acabou; S_LIMITE; -1 = laço longo, sem acesso à memória */
{
    static unsigned passos;
    int jr = 0, s;
    conferindo = 0; n_ac = n_fora = 0; carga_reg = 0u; passos = 0u;
    if ((s = setjmp(sair)) != 0) return s;
    for (;;) {
        if (c->pc == VOLTA) return 0;
        if (!codigo_em(c->pc)) { if (atual->fn) return 0; chamada_fora(c, c->pc); carga_reg = 0u; continue; }
        if (!passo(c, &jr)) return 0;
        if (jr && atual->fn) return 0;                   /* rotina folha: acaba no jr, vá para onde for */
        if (jr) carga_reg = 0u;                          /* salto calculado com valor sorteado: não serve para o aviso */
        jr = 0;
        executadas++;
        if (++passos > MAX_PASSOS) return -1;
    }
}

/* o ps2_nat_chamar do nativo.c (opção chamada_direta) procura a função recompilada por aqui */
int psx_dispatch_game_compiled(CPUState *cpu, uint32_t addr)
{
    if (addr == VOLTA || codigo_em(addr)) return 0;
    chamada_fora(cpu, addr);
    return 1;
}
int ps2_nat_executar(CPUState *cpu, uint32_t ini, void (*nat)(CPUState *)) { (void)ini; nat(cpu); return 1; }

static int nativa(CPUState *c)
{
    int s, jr = 0;
    conferindo = 1; i_ac = i_fora = 0; carga_reg = 0u;
    if ((s = setjmp(sair)) != 0) return s;
    if (atual->fn) { atual->fn(c); return 0; }
    for (;;) {
        if (c->pc == VOLTA) return 0;
        if (!codigo_em(c->pc)) { chamada_fora(c, c->pc); continue; }
        if (ps2_nat_regiao(c, c->pc)) { carga_reg = 0u; continue; }
        if (!passo(c, &jr)) return 0;
        if (jr) carga_reg = 0u;                          /* como na original */
        jr = 0;
        devolvidas++;
    }
}

static void demorou(int s)
{
    /* laço sem fim dentro da nativa: não há como voltar com segurança; diz onde e sai */
    static const char m[] = "nativo_test: a nativa não terminou (laço sem fim) em ";
    (void)s;
    if (write(1, m, sizeof m - 1u) < 0 || write(1, atual->nome, strlen(atual->nome)) < 0 || write(1, "\n", 1) < 0) _exit(3);
    _exit(3);
}

static void estado_inicial(CPUState *c)
{
    unsigned i;
    memset(c, 0, sizeof *c);
    for (i = 1; i < 32u; i++) c->gpr[i] = valor(i);
    c->gpr[29] = 0x801FF000u - ((uint32_t)sorte(29u) & 0x7F8u);
    c->gpr[31] = VOLTA;
    c->hi = valor(32u); c->lo = valor(33u);
    for (i = 0; i < 32u; i++) c->cop0[i] = valor(64u + i);
    for (i = 0; i < 32u; i++) { gte_write_ctrl(c, (uint8_t)i, valor(128u + i)); gte_write_data(c, (uint8_t)i, valor(192u + i)); }
}

static void juntar_constantes(void)
{
    unsigned i;
    uint32_t a;
    n_constantes = 0;
    for (i = 0; i < atual->n; i++)
        for (a = atual->faixas[i].ini; a <= atual->faixas[i].fim && n_constantes < 4096u; a += 4u) {
            uint32_t w = *codigo_em(a), op = w >> 26;
            if (op >= 8u && op <= 0xEu) constantes[n_constantes++] = op >= 0xCu ? w & 0xFFFFu : (uint32_t)(int32_t)(int16_t)w;
        }
}

#define GUARDADOS 512u
static Receita guardado[GUARDADOS];

static int testar(const NtRotina *rot, unsigned long casos, uint64_t semente)
{
    unsigned n_guard = 0, total = 0, vistas = 0, i;
    unsigned long t, feitos = 0, cortados = 0;
    const char *falha = NULL;
    atual = rot;
    for (i = 0; i < rot->n; i++) total += (rot->faixas[i].fim - rot->faixas[i].ini) / 4u + 1u;
    visto = calloc(total, 1);
    if (!visto) return 1;
    n_avisos = 0; devolvidas = executadas = 0;
    juntar_constantes();
    for (t = 0; t < casos && !falha; t++) {
        uint64_t h = mistura(semente ^ mistura(t) ^ ((uint64_t)rot->faixas[0].ini << 32));
        CPUState ini, o, n;
        struct itimerval prazo = { { 0, 0 }, { 5, 0 } }, nada = { { 0, 0 }, { 0, 0 } };
        int ro, rn;
        if (n_guard && (h & 3u)) {                       /* 3 em 4: variação de um caso guardado */
            rec = guardado[(h >> 8) % n_guard];
            if (rec.n == CAMADAS) { memmove(&rec.s[1], &rec.s[2], (CAMADAS - 2u) * sizeof rec.s[0]); rec.n--; }
            rec.s[rec.n++] = mistura(h);
        } else { rec.n = 1u; rec.s[0] = mistura(h); }
        marca_caso++;
        estado_inicial(&ini);
        /* região: qualquer endereço que ela aceita (7 em 8) ou qualquer instrução dela */
        ini.pc = rot->fn ? rot->faixas[0].ini : endereco_do_codigo(sorte(0x4000000000ull));
        novos = 0;
        o = ini;
        ro = original(&o);
        if (novos && n_guard < GUARDADOS) guardado[n_guard++] = rec;
        else if (novos) guardado[(h >> 20) % GUARDADOS] = rec;
        if (ro < 0) { cortados++; continue; }
        n = ini;
        setitimer(ITIMER_REAL, &prazo, NULL);
        rn = nativa(&n);
        setitimer(ITIMER_REAL, &nada, NULL);
        feitos++;
        if (rn == S_ERRO) falha = erro;
        else if (rn != ro) { snprintf(erro, sizeof erro, "a original %s e a nativa %s", ro ? "passou do limite" : "acabou", rn ? "passou do limite" : "acabou"); falha = erro; }
        else if (!rn) {
            if (i_ac != n_ac || i_fora != n_fora) { snprintf(erro, sizeof erro, "a nativa acabou com %u acessos e %u chamadas; a original fez %u e %u (próximo em %08X)", i_ac, i_fora, n_ac, n_fora, i_ac < n_ac ? ac[i_ac].pc : 0u); falha = erro; }
            else if (o.pc != n.pc) { snprintf(erro, sizeof erro, "destino original %08X nativa %08X", o.pc, n.pc); falha = erro; }
            else if (regs_diferentes(&o, &n, "no fim")) falha = erro;
        }
        if (falha) printf("nativo_test: %s DIFERENTE no caso %lu (entrada %08X)\n    %s\n", rot->nome, t, ini.pc, falha);
    }
    for (i = 0; i < total; i++) vistas += visto[i];
    printf("nativo_test: %-16s %s, %lu casos, %u de %u instruções exercitadas (%u%%)", rot->nome, falha ? "FALHOU" : "ok", feitos,
           vistas, total, total ? vistas * 100u / total : 0u);
    if (cortados) printf(", %lu casos sem fim ignorados", cortados);
    if (devolvidas) printf(", %.1f%% devolvido ao código recompilado", (double)devolvidas * 100.0 / (double)(executadas ? executadas : 1u));
    printf("\n");
    if (getenv("NT_FALTAM")) {                           /* quais instruções nenhum caso alcançou */
        unsigned base = 0, f;
        for (f = 0; f < rot->n; f++) {
            uint32_t a, de = 0u;
            for (a = rot->faixas[f].ini; a <= rot->faixas[f].fim + 4u; a += 4u) {
                int falta = a <= rot->faixas[f].fim && !visto[base + (a - rot->faixas[f].ini) / 4u];
                if (falta && !de) de = a;
                if (!falta && de) { printf("    sem teste: %08X-%08X\n", de, a - 4u); de = 0u; }
            }
            base += (rot->faixas[f].fim - rot->faixas[f].ini) / 4u + 1u;
        }
    }
    for (i = 0; i < n_avisos; i++)
        printf("    atraso de carga: %08X lê o valor velho do registrador que %08X acabou de carregar (o C gerado precisa da linha ATRASO)\n", avisos[i][0], avisos[i][1]);
    free(visto);
    fflush(stdout);
    return falha != NULL;
}

int main(int argc, char **argv)
{
    static uint8_t exe[0x200800];
    size_t n;
    unsigned i, k, erros = 0;
    unsigned long casos;
    uint64_t semente = argc > 3 ? strtoull(argv[3], NULL, 0) : 1u;
    FILE *f;
    if (argc < 3) { fprintf(stderr, "uso: nativo_test <EXE> <casos> [semente]\n"); return 2; }
    f = fopen(argv[1], "rb");
    if (!f) { fprintf(stderr, "nativo_test: sem %s\n", argv[1]); return 2; }
    n = fread(exe, 1, sizeof exe, f);
    fclose(f);
    if (n < 0x1000u || memcmp(exe, "PS-X EXE", 8)) { fprintf(stderr, "nativo_test: %s não é PS-X EXE\n", argv[1]); return 2; }
    casos = strtoul(argv[2], NULL, 0);
    memcpy(&exe_ini, exe + 0x18, 4);
    exe_tam = (uint32_t)(n - 0x800u) & ~3u;
    exe_dados = exe + 0x800;
    signal(SIGALRM, demorou);
    for (i = 0; i < nt_n; i++) {
        /* região de overlay: o ps2_nat_regiao confere na RAM se o código é o esperado */
        for (k = 0; k < nt_rotinas[i].n; k++)
            memcpy(&g_ps1_ram[nt_rotinas[i].faixas[k].ini & PS2_RAM_MASK], nt_rotinas[i].faixas[k].cod, nt_rotinas[i].faixas[k].fim - nt_rotinas[i].faixas[k].ini + 4u);
        /* região: 20 vezes mais casos (centenas de rotinas numa só) */
        erros += (unsigned)testar(&nt_rotinas[i], nt_rotinas[i].fn ? casos : casos * 20u, semente);
    }
    if (erros) { printf("nativo_test: %u de %u rotinas DIFERENTES da original\n", erros, nt_n); return 1; }
    printf("nativo_test: %u rotinas nativas iguais às originais: OK\n", nt_n);
    return 0;
}
