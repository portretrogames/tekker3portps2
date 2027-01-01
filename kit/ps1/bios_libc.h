/*
 * bios_libc.h — a libc e o heap da BIOS do PS1 (tabela A0), incluído só pelo bios_hle.c.
 *
 * 0.26.0 (Crash 1): strings, memória, ctype e números. 0.59.0: o resto (heap, strtol, strtok, strstr, qsort...) e as
 * manias da BIOS de verdade, conferidas com os testes do nugget (testes/nugget), que foram gravados em consoles.
 * As manias parecem erros, mas um jogo que chama a BIOS foi testado com elas: ficam como estão no console.
 *
 * O comportamento do heap, do qsort, do bsearch e do strtok foi estudado no OpenBIOS do nugget
 * (github.com/pcsx-redux/nugget, openbios/kernel/alloc.c e libcmisc.c); o código daqui é outro, sobre a RAM do PS1, mas
 * segue os mesmos passos, então fica o aviso da licença de lá:
 *
 *   MIT License. Copyright (c) 2025 PCSX-Redux authors
 *   Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated
 *   documentation files (the "Software"), to deal in the Software without restriction, including without limitation the
 *   rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to
 *   permit persons to whom the Software is furnished to do so, subject to the following conditions: The above copyright
 *   notice and this permission notice shall be included in all copies or substantial portions of the Software.
 *   THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE
 *   WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR
 *   COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR
 *   OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
 */
#ifndef PS2_BIOS_LIBC_H
#define PS2_BIOS_LIBC_H

/* ---------------- ponteiros do jogo ---------------- */

/* 0.59.0 (K5): o jogo pode passar à BIOS um ponteiro do scratchpad (1F800000-1F8003FF). Os ps2_ram_* mascaram o
 * endereço para os 2 MB da RAM: a cópia caía no começo dela. */
static inline int no_spad(uint32_t a) { return (a & 0x7FFFFC00u) == 0x1F800000u; }
static inline uint32_t bl8(uint32_t a)  { return no_spad(a) ? g_ps2_scratchpad[a & 0x3FFu] : ps2_ram_get8(a); }
static inline uint32_t bl32(uint32_t a) { return no_spad(a) ? *(const ps2_u32a *)&g_ps2_scratchpad[a & 0x3FCu] : ps2_ram_get32(a); }
static inline void bg8(uint32_t a, uint32_t v)  { if (no_spad(a)) g_ps2_scratchpad[a & 0x3FFu] = (uint8_t)v; else ps2_ram_set8(a, (uint8_t)v); }
static inline void bg32(uint32_t a, uint32_t v) { if (no_spad(a)) *(ps2_u32a *)&g_ps2_scratchpad[a & 0x3FCu] = v; else ps2_ram_set32(a, v); }

/* cópia para a frente; o caso comum (RAM -> RAM) sem testar o scratchpad a cada byte */
static void bl_copiar(uint32_t d, uint32_t s, uint32_t n)
{
    uint32_t i;
    if (no_spad(d) || no_spad(s)) for (i = 0; i < n; i++) bg8(d + i, bl8(s + i));
    else for (i = 0; i < n; i++) ps2_ram_set8(d + i, ps2_ram_get8(s + i));
}
static void bl_encher(uint32_t d, uint32_t v, uint32_t n)
{
    uint32_t i;
    if (no_spad(d)) for (i = 0; i < n; i++) bg8(d + i, v);
    else for (i = 0; i < n; i++) ps2_ram_set8(d + i, (uint8_t)v);
}

/* ---------------- heap (A0:33 a A0:39; o do kernel: B0:00, B0:01, C0:08) ---------------- */

/*
 * Antes da 0.59.0 o malloc da BIOS devolvia 0. Bloco = 1 palavra de cabeçalho (tamanho em bytes dos dados; bit 0 =
 * livre) + dados. Os blocos vão um atrás do outro até a palavra HEAP_FIM. free só liga o bit; blocos livres vizinhos são
 * juntados na procura. Como no console:
 *  - sem espaço, malloc devolve -1 se o último bloco está em uso, e 0 se está livre;
 *  - realloc que cresce por cima dos vizinhos livres não conta os cabeçalhos deles.
 */
#define HEAP_FIM   0xFFFFFFFEu
#define HEAP_LIVRE 1u
#define HEAP_CHEIO 0xFFFFFFFFu
typedef struct { uint32_t base, topo, limite, proc, tam; } HeapBios;   /* topo = onde nasce bloco novo; proc = onde a procura começa */
static HeapBios heap_jogo, heap_kernel;

/* endereço do cabeçalho seguinte; 0 se o heap está estragado (o console andaria para fora da memória ou em círculo) */
static uint32_t heap_seguinte(uint32_t bloco, uint32_t cab)
{
    uint32_t p = bloco + 4u + (cab & ~3u), f = p & 0x1FFFFFFFu;
    return (p > bloco && (f < PS2_RAM_MIRROR_SIZE || no_spad(p))) ? p : 0u;
}

static void heap_iniciar(HeapBios *h, uint32_t base, uint32_t tam)
{
    h->base = (base + 3u) & ~3u;
    h->topo = 0; h->proc = 0;
    h->limite = h->base + (tam & ~3u);
    h->tam = tam;
    bg32(h->base, 0);
}

static uint32_t heap_malloc(HeapBios *h, uint32_t n)
{
    uint32_t topo, bloco, ult_livre = 0;
    int vazio, deu_volta = 0;
    n = (n + 3u) & ~3u;
    if (!h->base) return 0;
    vazio = h->topo == 0u;
    if (vazio) {
        if (h->base > h->limite) return 0;
        bg32(h->base, HEAP_FIM);
    }
    topo = vazio ? h->base : h->topo;
    bloco = vazio ? h->base : h->proc;
    for (;;) {
        uint32_t cab = bl32(bloco), livre = cab & HEAP_LIVRE, cabe = cab & ~HEAP_LIVRE, prox;
        if (cab == HEAP_FIM) {
            uint32_t mais = n;
            if (!deu_volta) { deu_volta = 1; ult_livre = 0; bloco = h->base; continue; }
            /* não achou: um bloco livre novo no topo, e procura de novo a partir dele */
            if (topo == h->limite && n) {            /* a marca de fim caiu no limite: o console passa dele */
                if (bloco != topo) return 0;
                if (h->tam > mais) mais = h->tam;
                prox = heap_seguinte(topo, mais);
                if (!prox) return 0;
                h->limite = prox;
            }
            if (topo >= h->limite || mais / 4u >= (h->limite - topo) / 4u) {
                if (vazio) { h->base += 4u; return 0; }
                h->proc = ult_livre ? ult_livre : bloco;
                return ult_livre ? 0u : HEAP_CHEIO;
            }
            bg32(topo, mais | HEAP_LIVRE);
            topo += 4u + (mais & ~3u);
            bg32(topo, HEAP_FIM);
            h->topo = topo;
            vazio = 0;
            if (ult_livre) bloco = ult_livre;
            continue;
        }
        if (livre && cabe >= n) {
            if (cabe > n) bg32(bloco + 4u + n, (cabe - n - 4u) | HEAP_LIVRE);
            bg32(bloco, n);
            h->proc = bloco;
            return bloco + 4u;
        }
        prox = heap_seguinte(bloco, cab);
        if (!prox) return 0;
        ult_livre = 0;
        if (livre) {
            uint32_t viz = bl32(prox);
            if (viz & HEAP_LIVRE) {                  /* junta com o vizinho livre e olha este de novo */
                uint32_t soma = cabe + 4u + (viz & ~HEAP_LIVRE);
                if (soma <= cabe) return 0;
                bg32(bloco, soma | HEAP_LIVRE);
                continue;
            }
            ult_livre = bloco;
        }
        bloco = prox;
    }
}

static void heap_free(uint32_t p) { if (p) bg32(p - 4u, bl32(p - 4u) | HEAP_LIVRE); }

static uint32_t heap_realloc(HeapBios *h, uint32_t p, uint32_t n)
{
    uint32_t alvo = (n + 3u) & ~3u, bloco = p - 4u, cab, tem, livre, prox, novo;
    if (!p) return heap_malloc(h, n);
    if (!n) { heap_free(p); return 0; }
    cab = bl32(bloco); livre = cab & HEAP_LIVRE; tem = cab & ~HEAP_LIVRE;
    prox = heap_seguinte(bloco, tem);
    while (prox && tem < alvo) {
        uint32_t c = bl32(prox);
        if (c == HEAP_FIM) {
            uint32_t mais = alvo - tem, fim = heap_seguinte(prox - 4u, mais);
            /* o console compara palavras com bytes, sem sinal */
            uint32_t sobra = (uint32_t)((int32_t)(h->limite - prox) / 4 - 3);
            if (sobra >= mais && fim) { bg32(prox, mais | HEAP_LIVRE); bg32(fim, HEAP_FIM); tem = alvo; }
            break;
        }
        if (!(c & HEAP_LIVRE)) break;
        tem += c & ~HEAP_LIVRE;
        prox = heap_seguinte(prox, c);
    }
    bg32(bloco, tem | livre);
    if (tem >= alvo) {
        if (tem > alvo) bg32(bloco + 4u + alvo, (tem - alvo - 4u) | HEAP_LIVRE);
        bg32(bloco, alvo | livre);
        return p;
    }
    novo = heap_malloc(h, n);
    if (!novo || novo == HEAP_CHEIO) return 0;
    bl_copiar(novo, p, n);
    heap_free(p);
    return novo;
}

static uint32_t heap_calloc(HeapBios *h, uint32_t n, uint32_t tam)
{
    uint32_t p = heap_malloc(h, n * tam);
    if (!p || p == HEAP_CHEIO) return 0;
    bl_encher(p, 0, n * tam);
    return p;
}

/* ---------------- números ---------------- */

static uint32_t bl_digito(uint32_t c)
{
    c &= 0xFFu;
    if (c - '0' < 10u) return c - '0';
    if (c - 'a' < 26u) return c - 'a' + 10u;
    if (c - 'A' < 26u) return c - 'A' + 10u;
    return 9999999u;
}

/*
 * Leitor de números da BIOS: só aceita '-' (nunca '+'), entende 0x e 0b em qualquer base, e a conta dá a volta em 32
 * bits. 'atoi' = 1: sem base pedida; um 0 na frente quer dizer octal. 'atoi' = 0 (strtol, strtoul, atob): 'o' na frente
 * quer dizer octal; base fora de 2..36 vale 10. *fim = onde parou.
 */
static uint32_t bl_numero(uint32_t s, uint32_t *fim, uint32_t base, int sinal, int atoi)
{
    uint32_t c, v = 0;
    int neg = 0;
    while ((c = bl8(s)) == ' ' || (c >= 9u && c <= 13u)) s++;
    if (sinal && c == '-') { neg = 1; c = bl8(++s); }
    if (atoi || base < 2u || base > 36u) base = 10;
    if (c == '0') {
        uint32_t d = bl8(s + 1u) | 0x20u;
        if (d == 'x') { base = 16; s += 2; }
        else if (d == 'b') { base = 2; s += 2; }
        else if (atoi) base = 8;
    } else if (!atoi && (c | 0x20u) == 'o') { base = 8; s++; }
    for (; (c = bl_digito(bl8(s))) < base; s++) v = v * base + c;
    if (fim) *fim = s;
    return neg ? 0u - v : v;
}

/* ---------------- strings e memória ---------------- */

static uint32_t bl_len(uint32_t s) { uint32_t n = 0; while (bl8(s + n)) n++; return n; }
static int bl_no_conjunto(uint32_t c, uint32_t conj)
{
    uint32_t d;
    while ((d = bl8(conj++)) != 0u) if (d == c) return 1;
    return 0;
}

/* strtok: trabalha numa cópia de 256 bytes no kernel (o texto do jogo não muda) e devolve ponteiro para ela. Lista de
 * separadores com um caractere só: pula os repetidos e perde a 1ª letra do pedaço seguinte. Com caracteres diferentes:
 * não pula nada, e separador repetido dá pedaço vazio. */
#define STRTOK_BUF 0x00006C00u            /* área livre do kernel falso, entre as fichas das threads e PAD_BIOS_FALSO */
static uint32_t strtok_pos;
static uint32_t bl_strtok(uint32_t s, uint32_t sep)
{
    uint32_t p, ini, i;
    if (s) {
        for (i = 0; i < 255u && bl8(s + i); i++) ps2_ram_set8(STRTOK_BUF + i, (uint8_t)bl8(s + i));
        ps2_ram_set8(STRTOK_BUF + i, 0);
        strtok_pos = STRTOK_BUF;
    }
    p = ini = strtok_pos;
    if (!p || !ps2_ram_get8(p)) return 0;
    while (ps2_ram_get8(p) && !bl_no_conjunto(ps2_ram_get8(p), sep)) p++;
    if (ps2_ram_get8(p)) {
        uint32_t c0 = bl8(sep);
        ps2_ram_set8(p++, 0);
        for (i = 0; bl8(sep + i) == c0; i++) {}
        if (!bl8(sep + i)) {
            while (ps2_ram_get8(p) && ps2_ram_get8(p) == c0) p++;
            if (ps2_ram_get8(p)) p++;
        }
    }
    strtok_pos = p;
    return ini | 0x80000000u;
}

/* 0.26.0: devolve 1 se tratou (v0 em *v0). As contagens têm sinal: negativa ou zero não faz nada (até a 0.58.0 uma
 * contagem negativa virava um laço de 4 bilhões de voltas). */
static uint32_t bl_rand = 0x24040001u;
static int bios_libc_a0(uint32_t num, uint32_t a0, uint32_t a1, uint32_t a2, uint32_t *v0)
{
    uint32_t i, r = 0, n = (int32_t)a2 > 0 ? a2 : 0u;
    uint32_t c, d;
    switch (num) {
    case 0x0A: r = bl_digito(a0); break;                                         /* todigit */
    case 0x0C: case 0x0D: r = bl_numero(a0, &i, a2, num == 0x0Du, 0); if (a1) bg32(a1, i); break;   /* strtoul/strtol */
    case 0x0E: case 0x0F: r = ((int32_t)a0 < 0) ? 0u - a0 : a0; break;           /* abs/labs */
    case 0x10: case 0x11: r = bl_numero(a0, NULL, 10, 1, 1); break;              /* atoi/atol */
    case 0x12: d = bl_numero(a0, &r, 10, 1, 0); bg32(a1, d); break;              /* atob(texto, *valor): devolve onde parou */
    case 0x15: case 0x16: {                                                      /* strcat/strncat */
        uint32_t dd;
        if (!a0 || !a1) break;
        dd = a0 + bl_len(a0);
        for (i = 0; (num == 0x15u || i < n) && (c = bl8(a1 + i)) != 0u; i++) bg8(dd + i, c);
        bg8(dd + i, 0); r = a0; break; }
    case 0x17: case 0x18:                                                        /* strcmp/strncmp: bytes com sinal */
        if (!a0 || !a1) { r = (uint32_t)((a0 != 0u) - (a1 != 0u)); break; }
        for (i = 0; num == 0x17u || i < n; i++) {
            c = bl8(a0 + i); d = bl8(a1 + i);
            if (c != d) { r = (uint32_t)((int32_t)(int8_t)c - (int32_t)(int8_t)d); break; }
            if (!c) break;
        }
        break;
    case 0x19:                                                                   /* strcpy */
        if (!a0 || !a1) break;
        i = 0; do { c = bl8(a1 + i); bg8(a0 + i, c); i++; } while (c);
        r = a0; break;
    case 0x1A:                                                                   /* strncpy */
        if (!a0 || !a1) break;
        for (i = 0; i < n && (c = bl8(a1 + i)) != 0u; i++) bg8(a0 + i, c);
        for (; i < n; i++) bg8(a0 + i, 0);
        r = a0; break;
    case 0x1B: r = a0 ? bl_len(a0) : 0u; break;                                  /* strlen */
    case 0x1C: case 0x1E:                                                        /* index/strchr */
        if (a0) for (i = a0;; i++) { c = bl8(i); if (c == (a1 & 0xFFu)) { r = i; break; } if (!c) break; }
        break;
    case 0x1D: case 0x1F:                                                        /* rindex/strrchr */
        if (a0) for (i = a0;; i++) { c = bl8(i); if (c == (a1 & 0xFFu)) r = i; if (!c) break; }
        break;
    case 0x20:                                                                   /* strpbrk: sem achar, devolve o texto */
        if (!a0 || !bl8(a0)) break;
        r = a0;
        for (i = a0; (c = bl8(i)) != 0u; i++) if (bl_no_conjunto(c, a1)) { r = i; break; }
        break;
    case 0x21: case 0x22:                                                        /* strspn/strcspn */
        while ((c = bl8(a0 + r)) != 0u && bl_no_conjunto(c, a1) == (num == 0x21u)) r++;
        break;
    case 0x23: r = bl_strtok(a0, a1); break;                                     /* strtok */
    case 0x24:                                                                   /* strstr: não volta atrás ("aab" em "aaab" = 0) */
        if (!a0 || !a1 || !bl8(a1)) break;
        for (i = a0; bl8(i);) {
            uint32_t k = 0;
            while ((d = bl8(a1 + k)) != 0u && bl8(i + k) == d) k++;
            if (!d) { r = i; break; }
            i += k ? k : 1u;
        }
        break;
    case 0x25: r = (a0 >= 'a' && a0 <= 'z') ? a0 - 32u : a0; break;             /* toupper */
    case 0x26: r = (a0 >= 'A' && a0 <= 'Z') ? a0 + 32u : a0; break;             /* tolower */
    case 0x27: if (a0) { bl_copiar(a1, a0, n); r = a0; } break;                  /* bcopy(src,dst,n): devolve src */
    case 0x28: if (a0 && (int32_t)a1 > 0) { bl_encher(a0, 0, a1); r = a0; } break; /* bzero */
    case 0x29: case 0x2D:                                                        /* bcmp/memcmp: a diferença dos bytes DEPOIS */
        if (a0 && a1) for (i = 0; i < n; i++)
            if (bl8(a0 + i) != bl8(a1 + i)) { r = bl8(a0 + i + 1u) - bl8(a1 + i + 1u); break; }
        break;
    case 0x2C:                                                                   /* memmove */
        if (a0 > a1 && a0 < a1 + n && a0) {       /* destino dentro da origem: de trás para a frente, e 1 byte a mais */
            for (i = n + 1u; i > 0; i--) bg8(a0 + i - 1u, bl8(a1 + i - 1u));
            r = a0; break;
        }
        /* fall through */
    case 0x2A: if (a0) bl_copiar(a0, a1, n); r = a0; break;                      /* memcpy */
    case 0x2B: if (a0 && n) { bl_encher(a0, a1, n); r = a0; } break;             /* memset: 0 se não encheu nada */
    case 0x2E: if (a0) for (i = 0; i < n; i++) if (bl8(a0 + i) == (a1 & 0xFFu)) { r = a0 + i; break; } break; /* memchr */
    case 0x2F: bl_rand = bl_rand * 1103515245u + 12345u; r = (bl_rand >> 16) & 0x7FFFu; break;  /* rand */
    case 0x30: bl_rand = a0; break;                                              /* srand */
    case 0x33: r = heap_malloc(&heap_jogo, a0); break;
    case 0x34: heap_free(a0); break;
    case 0x37: r = heap_calloc(&heap_jogo, a0, a1); break;
    case 0x38: r = heap_realloc(&heap_jogo, a0, a1); break;
    case 0x39: heap_iniciar(&heap_jogo, a0, a1); break;                          /* InitHeap */
    default: return 0;
    }
    *v0 = r;
    return 1;
}

/* ---------------- qsort, lsearch e bsearch (A0:31, 35, 36) ---------------- */

/*
 * Chamam a função de comparação do jogo. Ela roda no laço de despacho, como os tratadores de IRQ: a BIOS põe o pc nela
 * com ra = RET_COMPARA, e o "retorno" cai em compara_voltou, que segue de onde estava. Não pode ser uma chamada C
 * aninhada porque uma IRQ no meio da comparação sai dela com longjmp.
 * O qsort é o quicksort da BIOS (pivô do meio), com a mesma ordem para elementos iguais. O bsearch olha o COMEÇO de cada
 * metade: acha menos do que devia, como no console.
 */
#define RET_COMPARA 0x00000F10u
typedef struct {
    uint32_t num, base, tam, cmp, chave, ra, sp;
    int32_t  n, lo, hi, i, j;
    int      excecao, fase, np;
    struct { int32_t lo, hi; } pend[72];
} Ordenacao;
static Ordenacao ord[3];                 /* um tratador de IRQ pode ordenar no meio da ordenação do jogo */
static int ord_n;

static void ord_troca(const Ordenacao *o, int32_t a, int32_t b)
{
    uint32_t pa = o->base + (uint32_t)a * o->tam, pb = o->base + (uint32_t)b * o->tam, k;
    for (k = 0; k < o->tam; k++) { uint32_t t = bl8(pa + k); bg8(pa + k, bl8(pb + k)); bg8(pb + k, t); }
}

/* chama a comparação do jogo com (x, y); os 4 lugares de argumento da pilha são de quem chama (aqui, a BIOS) */
static void ord_compara(CPUState *cpu, const Ordenacao *o, uint32_t x, uint32_t y)
{
    cpu->gpr[4] = x; cpu->gpr[5] = y;
    cpu->gpr[29] = o->sp - 32u;
    cpu->gpr[31] = RET_COMPARA;
    cpu->pc = o->cmp;
}

static void ord_fim(CPUState *cpu, uint32_t v0)
{
    const Ordenacao *o = &ord[--ord_n];
    cpu->gpr[2] = v0; cpu->gpr[29] = o->sp; cpu->gpr[31] = o->ra; cpu->pc = o->ra;
}

/* um passo; 'r' = resultado da última comparação (fase 0 = ainda não houve nenhuma) */
static void ord_passo(CPUState *cpu, int32_t r)
{
    Ordenacao *o = &ord[ord_n - 1];
#define EL(k) (o->base + (uint32_t)(k) * o->tam)
    if (o->num == 0x35u) {                                       /* lsearch: i = elemento em teste */
        if (o->fase && r == 0) { ord_fim(cpu, EL(o->i)); return; }
        if (o->fase) o->i++;
        o->fase = 1;
        if (o->i < o->n) ord_compara(cpu, o, o->chave, EL(o->i)); else ord_fim(cpu, 0);
        return;
    }
    if (o->num == 0x36u) {                                       /* bsearch: i = elemento, n = quantos faltam */
        if (o->fase == 2) { ord_fim(cpu, r == 0 ? EL(o->i) : 0u); return; }
        if (o->fase == 1) {
            int32_t meio = o->n / 2;
            if (r < 0) { o->i += meio + 1; o->n -= meio + 1; } else o->n = meio;
        }
        o->fase = o->n > 0 ? 1 : 2;
        ord_compara(cpu, o, EL(o->i), o->chave);
        return;
    }
    /* qsort: fase 0 = pegar um trecho; 1 = voltou comparando i; 2 = voltou comparando j */
    for (;;) {
        if (o->fase == 0) {
            if (o->np == 0) { ord_fim(cpu, 0); return; }
            o->np--;
            o->lo = o->pend[o->np].lo; o->hi = o->pend[o->np].hi;
            if (o->lo >= o->hi) continue;
            ord_troca(o, o->lo + (o->hi - o->lo) / 2, o->hi);    /* pivô no fim */
            o->i = o->lo; o->j = o->hi - 1;
            o->fase = 1;
            ord_compara(cpu, o, EL(o->i), EL(o->hi));
            return;
        }
        if (o->fase == 1) {
            if (r < 0 && o->i < o->hi) {                         /* o limite só vale para comparação incoerente */
                o->i++;
                ord_compara(cpu, o, EL(o->i), EL(o->hi));
                return;
            }
            o->fase = 2;
            if (o->j > o->i) { ord_compara(cpu, o, EL(o->j), EL(o->hi)); return; }
        } else if (r > 0 && --o->j > o->i) {
            ord_compara(cpu, o, EL(o->j), EL(o->hi));
            return;
        }
        if (o->i < o->j) {
            ord_troca(o, o->i, o->j);
            o->i++; o->j--;
            o->fase = 1;
            ord_compara(cpu, o, EL(o->i), EL(o->hi));
            return;
        }
        ord_troca(o, o->i, o->hi);
        {   /* primeiro a esquerda, como a BIOS; com a lista cheia, a metade menor primeiro (não passa de 32 a mais) */
            int32_t e0 = o->lo, e1 = o->i - 1, d0 = o->i + 1, d1 = o->hi;
            int esq = o->np < 32 || e1 - e0 <= d1 - d0;
            o->pend[o->np].lo = esq ? d0 : e0; o->pend[o->np++].hi = esq ? d1 : e1;
            o->pend[o->np].lo = esq ? e0 : d0; o->pend[o->np++].hi = esq ? e1 : d1;
        }
        o->fase = 0;
    }
#undef EL
}

static int bios_ordena_a0(CPUState *cpu, uint32_t num, int excecao)
{
    const uint32_t *g = cpu->gpr;
    Ordenacao *o;
    if (num != 0x31u && num != 0x35u && num != 0x36u) return 0;
    /* a comparação saiu com longjmp: a ordenação de antes ficou para trás (a pilha já voltou para cima dela) */
    while (ord_n && ord[ord_n - 1].excecao == excecao && ord[ord_n - 1].sp <= g[29]) ord_n--;
    if (ord_n == (int)(sizeof ord / sizeof ord[0])) return 0;
    o = &ord[ord_n++];
    memset(o, 0, sizeof *o);
    o->num = num; o->ra = g[31]; o->sp = g[29]; o->excecao = excecao;
    if (num == 0x31u) {                                          /* qsort(base, n, tam, cmp) */
        o->base = g[4]; o->tam = g[6]; o->cmp = g[7];
        o->pend[0].lo = 0; o->pend[0].hi = (int32_t)g[5] - 1; o->np = 1;
    } else {                                                     /* lsearch/bsearch(chave, base, n, tam, cmp) */
        o->chave = g[4]; o->base = g[5]; o->n = (int32_t)g[6]; o->tam = g[7]; o->cmp = bl32(g[29] + 16u);
    }
    ord_passo(cpu, 0);
    return 1;
}

#endif
