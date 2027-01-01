/*
 * cdrom.h — controlador de CD-ROM do PS1 (0x1F801800-0x1F801803).
 *
 * Lê o disco de uma imagem .bin (setores de 2352 bytes) e responde aos
 * comandos da libcd da Sony com as interrupções (INT1..INT5) certas.
 * XA e CD-DA tocam em som.c (V47 e V59).
 */
#ifndef PS2_CDROM_H
#define PS2_CDROM_H

#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* Faixas do disco (Redump): .bin de cada uma / 2352. A 2 e a 3 começam com
 * 2 s de pregap (INDEX 00) dentro do próprio arquivo. */
#define PS2_CD_T1_SETORES 268934u
#define PS2_CD_T2_SETORES 11778u
#define PS2_CD_T3_SETORES 11923u

/* V59 (som.c): o CD-DA parou sozinho. normal = 1: fim da faixa (com
 * Autopause, INT4 = DataEnd); 0: erro de leitura (só para). */
void     ps2_cdrom_cdda_fim(int normal);

/* Procura a imagem do disco (ver cdrom.c) a partir da pasta do ELF. */
int      ps2_cdrom_abrir(const char *pasta_elf);
void     ps2_cdrom_reset(void);
int      ps2_cdrom_ler_dados(uint32_t lba, uint8_t *dst2048);  /* ISO9660 */
uint8_t  ps2_cdrom_read(uint32_t reg);           /* reg = 0..3 */
void     ps2_cdrom_write(uint32_t reg, uint8_t v);
void     ps2_cdrom_update(uint32_t ciclos_ps1);  /* chamado periodicamente */
/* 0.55.0: 1 = a leitura fora da sequência não para o jogo; o setor sai quando os dados chegarem (o port liga no começo) */
extern int ps2_cdrom_sem_espera;
void     ps2_cdrom_dma(uint32_t madr, uint32_t palavras);   /* DMA canal 3 */

/* 0.13.0: caminho de um arquivo do jogo na pasta; 'variante' 0 = pasta + nome; 1 = com ";1" no fim, só
 * quando a pasta é o disco (cdrom0:, o ELF rodando de dentro da ISO do criador: o ISO9660 guarda NOME;1).
 * Volta 0 quando não há essa variante. */
static inline int ps2_cdrom_caminho(char *saida, unsigned tam, const char *pasta, const char *nome, int variante)
{   /* inline (0.13.1): som.c usa sem depender do cdrom.c (o som_test do Tekken liga só o som.c) */
    int n;
    if (variante < 0 || variante > 1 || (variante == 1 && strncmp(pasta, "cdrom", 5) != 0)) return 0;
    n = snprintf(saida, tam, "%s%s%s", pasta, nome, variante ? ";1" : "");
    return n > 0 && (unsigned)n < tam;
}

/* 0.32.0: comandos do jogo ao CD fora o GetStat (o port vê se o CD está parado) */
extern volatile uint32_t ps2_cd_n_cmd;

#endif
