/* exe.c — ver exe.h. Veio do main.c do Tekken 3 (V61) sem mudar o que faz: o cabeçalho agora é lido num lugar só. */
#include "exe.h"
#include "cdrom.h"
#include "ram.h"
#include "jogo_ganchos.h"

#include <stdio.h>
#include <string.h>

static uint32_t le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

int ps1_exe_cabecalho(const uint8_t cab[PS1_EXE_CABECALHO], Ps1Exe *e)
{
    if (memcmp(cab, "PS-X EXE", 8) != 0) return 0;
    e->pc0    = le32(cab + 0x10);
    e->gp0    = le32(cab + 0x14);
    e->t_addr = le32(cab + 0x18);
    e->t_size = le32(cab + 0x1C);
    e->s_addr = le32(cab + 0x30);
    e->s_size = le32(cab + 0x34);
    return ps2_ram_hit(e->t_addr) && e->t_size <= PS2_RAM_SIZE - (e->t_addr & PS2_RAM_MASK);
}

/* O código acabou de chegar na RAM: detecção de código sujo e páginas do despacho. */
static void registrar(const Ps1Exe *e)
{
    ps2_cod_registrar(e->t_addr, e->t_size);
    ps2_despacho_paginas_de_codigo();
}

int ps1_exe_carregar_arquivo(const char *caminho, Ps1Exe *e)
{
    uint8_t cab[PS1_EXE_CABECALHO];
    FILE *f = fopen(caminho, "rb");
    int ok;
    if (f == NULL) return 0;
    ok = fread(cab, 1, sizeof(cab), f) == sizeof(cab) && ps1_exe_cabecalho(cab, e) &&
         fread(ps2_ram_data() + (e->t_addr & PS2_RAM_MASK), 1, e->t_size, f) == e->t_size;
    fclose(f);
    if (ok) registrar(e);
    return ok;
}

/* Revisão 0.12.0: o BOOT do SYSTEM.CNF pode vir em minúsculas ("cdrom:\\slus_004.02;1"); os nomes da ISO
 * são em maiúsculas. Compara letras ASCII sem diferenciar. */
static int igual_sem_caixa(const uint8_t *a, const char *b, size_t n)
{
    size_t i;
    for (i = 0; i < n; i++) {
        uint8_t x = a[i], y = (uint8_t)b[i];
        if (x >= 'a' && x <= 'z') x = (uint8_t)(x - 32);
        if (y >= 'a' && y <= 'z') y = (uint8_t)(y - 32);
        if (x != y) return 0;
    }
    return 1;
}

/* Procura 'nome' (sem ";1") num diretório ISO9660. */
static int iso_achar(uint32_t dir_lba, uint32_t dir_tam, const char *nome, size_t nlen,
                     uint32_t *lba, uint32_t *tam)
{
    static uint8_t s[2048];
    uint32_t pos;
    if (dir_tam > 256u * 2048u) dir_tam = 256u * 2048u;   /* diretório corrompido */
    for (pos = 0; pos < dir_tam; pos += 2048u) {
        uint32_t o = 0;
        if (!ps2_cdrom_ler_dados(dir_lba + pos / 2048u, s)) return 0;
        while (o < 2048u && s[o]) {
            uint32_t reg = s[o];                /* tamanho do registro */
            uint8_t n;
            /* registro tem de caber no setor e conter o nome inteiro */
            if (reg < 34u || reg > 2048u - o) break;
            n = s[o + 32];
            if (33u + n > reg) break;
            if (nlen && n >= nlen && igual_sem_caixa(s + o + 33, nome, nlen) &&
                (n == nlen || s[o + 33 + nlen] == ';')) {
                *lba = le32(s + o + 2);
                *tam = le32(s + o + 10);
                return 1;
            }
            o += s[o];
        }
    }
    return 0;
}

int ps1_exe_carregar_do_disco(const char *padrao, Ps1Exe *e)
{
    static uint8_t setor[2048];
    char boot[128] = "";
    uint32_t dir_lba, dir_tam, lba = 0, tam = 0, i;
    uint8_t *dst;
    const char *p;
    if (!ps2_cdrom_ler_dados(16, setor) || memcmp(setor + 1, "CD001", 5) != 0) return 0;
    dir_lba = le32(setor + 156 + 2);
    dir_tam = le32(setor + 156 + 10);
    /* SYSTEM.CNF: BOOT = cdrom:\PASTA\ARQUIVO;1 */
    if (iso_achar(dir_lba, dir_tam, "SYSTEM.CNF", 10, &lba, &tam) && ps2_cdrom_ler_dados(lba, setor)) {
        static char cnf[2049];                  /* o setor não tem NUL no fim */
        const char *b;
        memcpy(cnf, setor, 2048); cnf[tam < 2048u ? tam : 2048u] = '\0';
        b = strstr(cnf, "BOOT");
        if (b && (b = strchr(b, ':')) != NULL) {
            size_t k = 0;
            b++;
            while (*b == '\\' || *b == '/') b++;
            while (*b && *b != ';' && *b != '\r' && *b != '\n' && *b != ' ' && k + 1 < sizeof(boot))
                boot[k++] = *b++;
            boot[k] = '\0';
        }
    }
    if (!boot[0] && padrao) snprintf(boot, sizeof(boot), "%s", padrao);
    if (!boot[0]) return 0;
    /* percorre as pastas */
    p = boot;
    lba = 0;
    for (;;) {
        const char *fim = p;
        while (*fim && *fim != '\\' && *fim != '/') fim++;
        if (!iso_achar(dir_lba, dir_tam, p, (size_t)(fim - p), &lba, &tam)) { lba = 0; break; }
        if (!*fim) break;
        dir_lba = lba; dir_tam = tam;
        p = fim + 1;
    }
    if (!lba || !ps2_cdrom_ler_dados(lba, setor) || !ps1_exe_cabecalho(setor, e)) return 0;
    if (tam < PS1_EXE_CABECALHO || e->t_size > tam - PS1_EXE_CABECALHO) return 0;
    /* corpo começa em 0x800 (2º setor do arquivo) */
    dst = ps2_ram_data() + (e->t_addr & PS2_RAM_MASK);
    for (i = 0; i < e->t_size; i += 2048u) {
        uint32_t n = e->t_size - i < 2048u ? e->t_size - i : 2048u;
        if (!ps2_cdrom_ler_dados(lba + 1u + i / 2048u, setor)) return 0;
        memcpy(dst + i, setor, n);
    }
    registrar(e);
    return 1;
}

void ps1_exe_registradores(CPUState *cpu, const Ps1Exe *e)
{
    uint32_t sp = e->s_addr ? e->s_addr + e->s_size : 0x801FFFF0u;
    cpu->gpr[28] = e->gp0;   /* gp */
    cpu->gpr[29] = sp;       /* sp */
    cpu->gpr[30] = sp;       /* fp */
    cpu->pc = e->pc0;
}
