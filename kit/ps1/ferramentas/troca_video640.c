/* troca_video640.c - põe um vídeo MPEG-2 de 640 pontos no lugar de um STR de PS1, numa CÓPIA do disco (.bin 2352).
 *
 *   cc -O2 -o /tmp/troca_video640 kit/ps1/ferramentas/troca_video640.c
 *   /tmp/troca_video640 <copia.bin> <setor inicial do STR> <quadros> <novo.m2v> [KB adiantados, padrão 1800]
 *
 * novo.m2v: MPEG-2 progressivo, só quadros I e P, grupos fechados com cabeçalho de sequência em cada um, com
 * UM quadro a mais que o original (o último repetido: o decodificador entrega cada quadro quando o seguinte chega).
 * O fluxo é repartido nos mesmos setores dos quadros do original (kit/ps1/video640.h); a leitura, o ritmo e o som
 * XA não mudam. Só um port compilado com KIT_VIDEO640 mostra a imagem. Veio do port do Yu-Gi-Oh.
 * NUNCA rode na cópia única do jogo: o programa recusa o arquivo se ele for um atalho. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#define SETOR 2352
#define CAB 48               /* V640_CAB */
#define ANEL_KB 2752   /* KIT_VIDEO640_ANEL_KB do video640.c */
#define MAGICA 0x30343654u   /* V640_MAGICA */
#define MARGEM 4608          /* o IPU lê em blocos de 2048 e adianta a leitura: dois blocos e a fila dele */
#define MAX_FLUXO (64 << 20)

/* EDC e ECC do CD-ROM XA modo 2 forma 1 (ECMA-130), para o setor continuar válido em qualquer leitor. */
static uint8_t ecc_f[256], ecc_b[256]; static uint32_t edc_t[256];
static void tabelas_cd(void)
{
    for (unsigned i = 0; i < 256; i++) {
        unsigned j = (i << 1) ^ (i & 0x80 ? 0x11d : 0); uint32_t e = i;
        ecc_f[i] = (uint8_t)j; ecc_b[i ^ (j & 255)] = (uint8_t)i;
        for (int k = 0; k < 8; k++) e = (e >> 1) ^ (e & 1 ? 0xd8018001u : 0);
        edc_t[i] = e;
    }
}
static void ecc(const uint8_t *src, int maior, int menor, int mult, int inc, uint8_t *dest)
{
    int tam = maior * menor;
    for (int m = 0; m < maior; m++) {
        int i = (m >> 1) * mult + (m & 1); uint8_t a = 0, b = 0;
        for (int k = 0; k < menor; k++) {
            uint8_t t = src[i]; i += inc; if (i >= tam) i -= tam;
            a ^= t; b ^= t; a = ecc_f[a];
        }
        a = ecc_b[ecc_f[a] ^ b]; dest[m] = a; dest[m + maior] = a ^ b;
    }
}
static void fecha_setor(uint8_t *s)
{
    uint8_t cab[4]; uint32_t e = 0;
    for (int i = 16; i < 2072; i++) e = (e >> 8) ^ edc_t[(e ^ s[i]) & 255];
    for (int i = 0; i < 4; i++) s[2072 + i] = (uint8_t)(e >> (8 * i));
    memcpy(cab, s + 12, 4); memset(s + 12, 0, 4); /* na forma 1 o endereço conta como zero */
    ecc(s + 12, 86, 24, 2, 86, s + 2076);
    ecc(s + 12, 52, 43, 86, 88, s + 2248);
    memcpy(s + 12, cab, 4);
}

static void le16(uint8_t *p, unsigned v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void le32(uint8_t *p, uint32_t v) { le16(p, v & 0xffff); le16(p + 2, v >> 16); }
static unsigned de16(const uint8_t *p) { return p[0] | p[1] << 8; }
static void morre(const char *m) { fprintf(stderr, "ERRO: %s\n", m); exit(1); }


/* Um quadro do MDEC (versão 3) com um macrobloco só: o número do quadro vai nas cores (Cr e Cb) e Y = -400 é a
 * marca. Passa pelo descompactador do próprio jogo e chega inteiro ao MDEC (Video640_Mdec). */
static uint32_t bits_v; static int bits_n; static uint8_t *bits_p;
static void poe(unsigned v, int n)
{
    while (n--) {
        bits_v = bits_v << 1 | (v >> n & 1);
        if (++bits_n == 16) { le16(bits_p, bits_v); bits_p += 2; bits_n = 0; bits_v = 0; }
    }
}
static void dc(const char *cod, int dif)
{
    int n = 0, a = dif < 0 ? -dif : dif;
    while (a >> n) n++;
    for (; *cod; cod++) poe((unsigned)(*cod - '0'), 1);
    poe((unsigned)(dif < 0 ? dif + (1 << n) - 1 : dif), n);
    poe(2, 2); /* fim do bloco */
}
static void quadro_mdec(uint8_t *d, unsigned q)
{
    static const char *const croma[] = {"00", "01", "10", "110", "1110", "11110", "111110", "1111110"};
    unsigned v[2] = {q >> 7, q & 127}, i, n;
    memset(d, 0, 20);
    le16(d, 32); le16(d + 2, 0x3800); le16(d + 4, 1); le16(d + 6, 3);
    bits_p = d + 8; bits_n = 0; bits_v = 0;
    for (i = 0; i < 2; i++) { for (n = 0; v[i] >> n; n++) {} dc(croma[n], (int)v[i]); }
    dc("111110", -100);               /* Y1: 7 bits */
    for (i = 0; i < 3; i++) dc("100", 0);
    poe(0x3ff, 10);                   /* fim do quadro: dez bits 1 na versão 3 */
    while (bits_n) poe(0, 1);
    if (bits_p > d + 20) morre("quadro do MDEC grande demais");
}

int main(int argc, char **argv)
{
    static uint8_t fluxo[MAX_FLUXO + 65536], teste[SETOR];
    struct stat st; FILE *disco, *video; size_t tam, lidos; uint32_t pos = 0, seq = UINT32_MAX, folga = UINT32_MAX, maior = 0;
    uint32_t *grupo, *fim, adiante = 1800u * 1024u; uint8_t *copia;
    int n = 0, setor = 0, setores, quadros, inicio, alt = 0;
    if (argc < 5 || argc > 6) morre("uso: troca_video640 <copia do disco.bin> <setor inicial> <quadros> <novo.m2v> [KB adiantados]");
    inicio = atoi(argv[2]); quadros = atoi(argv[3]);
    if (argc == 6) {
        int kb = atoi(argv[5]);
        if (kb < 64 || kb > ANEL_KB - 72) morre("KB adiantados fora do que cabe no anel do port (64 a 2680)");
        adiante = (uint32_t)kb * 1024u;
    }
    if (inicio < 16 || quadros < 2 || quadros > 16383) morre("setor inicial ou número de quadros inválido");
    if (lstat(argv[1], &st) || !S_ISREG(st.st_mode) || st.st_nlink != 1) morre("o disco precisa ser uma cópia comum, não um atalho");
    grupo = calloc((size_t)quadros + 2, 4); fim = calloc((size_t)quadros + 2, 4);
    setores = quadros * 12;
    if ((long long)inicio * SETOR >= st.st_size) morre("o setor inicial está além do fim do disco");
    if ((long long)(inicio + (long long)setores) * SETOR > st.st_size) setores = (int)(st.st_size / SETOR) - inicio;
    copia = malloc((size_t)setores * SETOR);
    if (!grupo || !fim || !copia) morre("sem memória");
    if (!(video = fopen(argv[4], "rb"))) morre("não abri o vídeo novo");
    tam = fread(fluxo, 1, MAX_FLUXO, video);
    if (tam < 1000 || tam == MAX_FLUXO) morre("vídeo novo vazio ou grande demais");
    fclose(video);
    for (size_t i = 0; i + 8 < tam; i++) {
        if (fluxo[i] || fluxo[i + 1] || fluxo[i + 2] != 1) continue;
        if (fluxo[i + 3] == 0xb3) {
            alt = (fluxo[i + 5] & 15) << 8 | fluxo[i + 6];
            if ((fluxo[i + 4] << 4 | fluxo[i + 5] >> 4) != 640 || alt != 448) morre("o vídeo não é 640x448");
            seq = (uint32_t)i;
        } else if (fluxo[i + 3] == 0) {
            int tipo = fluxo[i + 5] >> 3 & 7;
            if (n > quadros) morre("o vídeo tem quadros demais");
            if (tipo != 1 && tipo != 2) morre("só quadros I e P");
            if (n) fim[n - 1] = seq != UINT32_MAX ? seq : (uint32_t)i;
            grupo[n] = seq;
            if (seq != UINT32_MAX && tipo != 1) morre("um grupo não começa com quadro I");
            seq = UINT32_MAX; n++;
        }
    }
    if (n != quadros + 1) { fprintf(stderr, "ERRO: o vídeo tem %d quadros e precisa de %d (o último repetido)\n", n, quadros + 1); return 1; }
    if (grupo[0] != 0) morre("o vídeo não começa com um cabeçalho de sequência");
    fim[quadros] = (uint32_t)tam;
    memcpy(fluxo + tam, "\0\0\1\xb7", 4); tam += 4 + MARGEM * 2; /* fim de sequência e zeros */

    if (!(disco = fopen(argv[1], "r+b"))) morre("não abri o disco para gravar");
    fseek(disco, (long)inicio * SETOR, SEEK_SET);
    lidos = fread(copia, SETOR, (size_t)setores, disco);
    if (lidos != (size_t)setores) morre("disco curto");
    tabelas_cd();
    memcpy(teste, copia, SETOR); fecha_setor(teste);
    if (memcmp(teste, copia, SETOR)) morre("a conta do EDC/ECC não bate com a do disco (ou este vídeo já foi trocado por outra ferramenta)");

    for (int q = 1, g = 0; q <= quadros; q++) {
        static uint8_t dados[40 * 2016];
        int lista[40], k = 0, total = 0; uint32_t cabe, usado, gop = 0xffffffffu;
        while (setor < setores && k < (total ? total : 40)) {
            uint8_t *s = copia + (size_t)setor * SETOR;
            if (!(s[18] & 4)) {
                if (de16(s + 24) != 0x160 || de16(s + 26) != 0x8001 || de16(s + 32) != (unsigned)q || de16(s + 28) != (unsigned)k) morre("setor de vídeo inesperado: o setor inicial está certo?");
                total = (int)de16(s + 30); lista[k++] = setor;
                if (total < 1 || total > 32) morre("quadro com número de setores inesperado");
            }
            setor++;
        }
        if (!total || k != total) morre("quadro incompleto no disco");
        /* O quadro q sai quando o seguinte (índice q) está inteiro no anel, com a margem. */
        uint32_t precisa = fim[q] + MARGEM, gasto = q > 1 ? fim[q - 1] : 0;
        cabe = (uint32_t)total * 2016 - CAB;
        usado = (uint32_t)tam - pos < cabe ? (uint32_t)tam - pos : cabe;
        if (pos + usado > gasto + adiante) usado = gasto + adiante > pos ? gasto + adiante - pos : 0;
        if (pos + usado < precisa) { fprintf(stderr, "ERRO: o quadro %d precisa de %u bytes e só chegaram %u: baixe a taxa\n", q, precisa, pos + usado); return 1; }
        if (pos + usado - precisa < folga) folga = pos + usado - precisa;
        if (pos + usado - gasto > maior) maior = pos + usado - gasto;
        while (g <= quadros && (grupo[g] == UINT32_MAX || grupo[g] < pos)) g++;
        if (g <= quadros && grupo[g] < pos + usado) gop = (grupo[g] - pos) | (uint32_t)(g + 1) << 16;
        memset(dados, 0, sizeof(dados));
        quadro_mdec(dados, (unsigned)q);
        le32(dados + 20, MAGICA); le32(dados + 24, (uint32_t)q); le32(dados + 28, pos); le32(dados + 32, usado);
        le32(dados + 36, precisa); le32(dados + 40, gop); le32(dados + 44, (uint32_t)quadros);
        memcpy(dados + CAB, fluxo + pos, usado);
        pos += usado;
        for (int i = 0; i < total; i++) {
            uint8_t *s = copia + (size_t)lista[i] * SETOR;
            le32(s + 24 + 12, (uint32_t)total * 2016);
            memcpy(s + 24 + 20, dados, 8);
            memcpy(s + 24 + 32, dados + i * 2016, 2016);
            fecha_setor(s);
        }
    }
    fseek(disco, (long)inicio * SETOR, SEEK_SET);
    if (fwrite(copia, SETOR, (size_t)setor, disco) != (size_t)setor) morre("gravação falhou");
    if (fclose(disco)) morre("gravação falhou ao fechar");
    printf("ok: %d quadros em %d setores, %u bytes de vídeo, menor folga %u bytes, anel de pelo menos %u KB\n", quadros, setor,
           (unsigned)fim[quadros], (unsigned)folga, (unsigned)(maior / 1024 + 8));
    return 0;
}
