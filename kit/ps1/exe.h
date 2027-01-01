/*
 * exe.h — carregar o executável do jogo de PS1 (formato PS-X EXE) na RAM do PS1 (kit 0.12.0; veio do main.c
 * do Tekken 3, onde o mesmo cabeçalho era lido e conferido em dois lugares).
 *
 * Duas fontes: um arquivo solto (ex.: "host:SLUS_004.02", ao lado do ELF) ou de dentro da imagem do disco
 * (ISO9660 da faixa de dados, pelo cdrom.c: o caminho vem do BOOT do SYSTEM.CNF, como no PS1). Depois de
 * carregar, o código fica registrado para a detecção de código sobrescrito (codigo.c) e o despacho é avisado
 * (ps2_despacho_paginas_de_codigo, do port: ps1/jogo_ganchos.h).
 */
#ifndef PS1_EXE_H
#define PS1_EXE_H

#include <stdint.h>
#include "cpu_state.h"

typedef struct {
    uint32_t pc0, gp0;          /* entrada e $gp */
    uint32_t t_addr, t_size;    /* onde o corpo vai na RAM e o tamanho */
    uint32_t s_addr, s_size;    /* pilha (0 = a padrão da BIOS) */
} Ps1Exe;

enum { PS1_EXE_CABECALHO = 2048 };

/* Lê os campos de um cabeçalho de 2048 bytes. 1 = "PS-X EXE" e o corpo cabe na RAM do PS1. */
int ps1_exe_cabecalho(const uint8_t cab[PS1_EXE_CABECALHO], Ps1Exe *e);

/* Arquivo solto: lê cabeçalho e corpo para a RAM do PS1. 1 = carregado. */
int ps1_exe_carregar_arquivo(const char *caminho, Ps1Exe *e);

/* De dentro do disco aberto pelo cdrom.c: segue o BOOT do SYSTEM.CNF (ou 'padrao', ex. "SLUS_004.02", se o
 * SYSTEM.CNF não existir), pastas incluídas. 1 = carregado. */
int ps1_exe_carregar_do_disco(const char *padrao, Ps1Exe *e);

/* Registradores como a BIOS do PS1 deixa ao chamar o jogo: pc, gp, sp e fp (pilha do cabeçalho ou 0x801FFFF0). */
void ps1_exe_registradores(CPUState *cpu, const Ps1Exe *e);

#endif
