/*
 * memory.c — caminho "lento" da memória do PS1: RAM (para quem não usa o
 * inline), scratchpad de 1 KB e I/O.
 *
 * Endereço que não é RAM, scratchpad, E/S nem o controle de cache PARA a
 * execução (abort): o jogo nunca deveria chegar lá.
 */
#include "memory.h"
#include "ram.h"
#include "io.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef PSX_ENABLE_BLOCK_CYCLES
#error "O runtime PS2 nao usa contagem de ciclos (PSX_ENABLE_BLOCK_CYCLES)"
#endif

/* Acessos à RAM que chegam aqui são raros: o código gerado só manda KUSEG/KSEG1;
 * KSEG0 é resolvido em linha em fast_memory.h. */
#define SCRATCHPAD_BASE 0x1F800000u
#define SCRATCHPAD_SIZE 1024u

/* V56: definido em ram.c, dentro da janela da RAM (ram.h) */
#define scratchpad g_ps2_scratchpad

static void memory_unimplemented(uint32_t address, unsigned width, int write,
                                 uint32_t value)
{
    /* 0.35.1: diz o endereço antes de parar (no ELF de diagnóstico sai no log) */
    printf("MEM: acesso fora do mapa (%s de %u bytes) em %08x, valor %08x\n",
           write ? "escrita" : "leitura", width, (unsigned)address, (unsigned)value);
    abort();
}

/* 0.35.1: ROM da BIOS do PS1 (0x1FC00000, 512 KB) só para leitura. Não há BIOS
 * de verdade (a BIOS é HLE, bios_hle.c); só o texto da versão no fim da ROM,
 * que jogos leem para saber a região: "System ROM Version 4.1 12/16/97 A" em
 * 0x7FF32, com a letra da região em 0x7FF52 (A = América, J = Japão, E = Europa).
 * O Yu-Gi-Oh FM lê 0xBFC7FF52 logo depois de iniciar o som; antes, abort.
 * O resto da ROM lê 0. Outra região: -DPS1_BIOS_REGIAO="'E'". */
#ifndef PS1_BIOS_REGIAO
#define PS1_BIOS_REGIAO 'A'
#endif
#define BIOS_ROM_BASE 0x1FC00000u
#define BIOS_ROM_SIZE 0x80000u
#define BIOS_VERSAO_OFF 0x7FF32u
static const char bios_versao[] = "System ROM Version 4.1 12/16/97 ";   /* + a região */

/* 0.70.0: sem cartucho na porta de expansão (0x1F000000) o PS1 lê tudo em 1; e gravar nela ou na ROM da BIOS não faz
 * nada. Antes os dois paravam o jogo: a libetc e alguns jogos procuram cartucho ali. */
#define EXP1_BASE 0x1F000000u
#define EXP1_SIZE 0x800000u
static int exp1_hit(uint32_t address)
{
    uint32_t seg = address >> 29;
    return (seg == 0u || seg == 4u || seg == 5u) && (address & 0x1FFFFFFFu) - EXP1_BASE < EXP1_SIZE;
}

static int bios_rom_hit(uint32_t address)
{
    uint32_t seg = address >> 29;
    if (!(seg == 0u || seg == 4u || seg == 5u))
        return 0;
    return (address & 0x1FFFFFFFu) - BIOS_ROM_BASE < BIOS_ROM_SIZE;
}

static uint8_t bios_rom_byte(uint32_t address)
{
    uint32_t off = (address & 0x1FFFFFFFu) - BIOS_ROM_BASE;
    uint32_t n = (uint32_t)sizeof(bios_versao) - 1u;
    if (off - BIOS_VERSAO_OFF < n)
        return (uint8_t)bios_versao[off - BIOS_VERSAO_OFF];
    if (off == BIOS_VERSAO_OFF + n)
        return (uint8_t)PS1_BIOS_REGIAO;
    return 0;
}

static uint32_t bios_rom_ler(uint32_t address, unsigned width)
{
    uint32_t v = 0, i;
    address &= ~(width - 1u);
    for (i = 0; i < width; i++)
        v |= (uint32_t)bios_rom_byte(address + i) << (8u * i);
    return v;
}

/* Registrador de controle de cache (KSEG2 0xFFFE0130): só guarda. */
#define CACHE_CTRL 0xFFFE0130u
static uint32_t cache_ctrl;

/* Scratchpad só existe em KUSEG e KSEG0 (não em KSEG1). */
static int scratchpad_hit(uint32_t address, uint32_t *offset)
{
    uint32_t seg = address >> 29;
    uint32_t phys = address & 0x1FFFFFFFu;

    if (!(seg == 0u || seg == 4u))
        return 0;
    if (phys - SCRATCHPAD_BASE >= SCRATCHPAD_SIZE)
        return 0;
    *offset = phys - SCRATCHPAD_BASE;
    return 1;
}

void ps2_memory_init(CPUState *cpu)
{
    if (cpu == NULL) {
        abort();
    }
    ps2_ram_clear();
    memset(scratchpad, 0, SCRATCHPAD_SIZE);
    ps2_io_init();
    cache_ctrl = 0;
    cpu->read_byte = psx_read_byte;
    cpu->read_half = psx_read_half;
    cpu->read_word = psx_read_word;
    cpu->write_byte = psx_write_byte;
    cpu->write_half = psx_write_half;
    cpu->write_word = psx_write_word;
}

uint8_t psx_read_byte(uint32_t address)
{
    uint32_t off;
    if (ps2_ram_hit(address)) {
        return ps2_ram_get8(address);
    }
    if (scratchpad_hit(address, &off)) { return scratchpad[off]; }
    if (ps2_io_hit(address))
        return (uint8_t)ps2_io_read(address, 1u);
    if (address == CACHE_CTRL)
        return (uint8_t)cache_ctrl;
    if (bios_rom_hit(address))
        return (uint8_t)bios_rom_ler(address, 1u);
    if (exp1_hit(address))
        return (uint8_t)~0u;
    memory_unimplemented(address, 1u, 0, 0);
    return 0;
}

uint16_t psx_read_half(uint32_t address)
{
    uint32_t off;
    if (ps2_ram_hit(address)) {
        return ps2_ram_get16(address);
    }
    if (scratchpad_hit(address, &off)) { return *(const ps2_u16a *)&scratchpad[off & ~1u]; }
    if (ps2_io_hit(address))
        return (uint16_t)ps2_io_read(address, 2u);
    if (address == CACHE_CTRL)
        return (uint16_t)cache_ctrl;
    if (bios_rom_hit(address))
        return (uint16_t)bios_rom_ler(address, 2u);
    if (exp1_hit(address))
        return (uint16_t)~0u;
    memory_unimplemented(address, 2u, 0, 0);
    return 0;
}

uint32_t psx_read_word(uint32_t address)
{
    uint32_t off;
    if (ps2_ram_hit(address)) {
        return ps2_ram_get32(address);
    }
    if (scratchpad_hit(address, &off)) { return *(const ps2_u32a *)&scratchpad[off & ~3u]; }
    if (ps2_io_hit(address))
        return ps2_io_read(address, 4u);
    if (address == CACHE_CTRL)
        return cache_ctrl;
    if (bios_rom_hit(address))
        return bios_rom_ler(address, 4u);
    if (exp1_hit(address))
        return (uint32_t)~0u;
    memory_unimplemented(address, 4u, 0, 0);
    return 0;
}

void psx_write_byte(uint32_t address, uint8_t value)
{
    uint32_t off;
    if (ps2_ram_hit(address)) { ps2_ram_set8(address, value); return; }
    if (scratchpad_hit(address, &off)) { scratchpad[off] = value; return; }
    if (ps2_io_hit(address)) { ps2_io_write(address, value, 1u); return; }
    if (address == CACHE_CTRL) { cache_ctrl = value; return; }
    if (bios_rom_hit(address) || exp1_hit(address)) return;
    memory_unimplemented(address, 1u, 1, value);
}

void psx_write_half(uint32_t address, uint16_t value)
{
    uint32_t off;
    if (ps2_ram_hit(address)) { ps2_ram_set16(address, value); return; }
    if (scratchpad_hit(address, &off)) {
        *(ps2_u16a *)&scratchpad[off & ~1u] = value;
        return;
    }
    if (ps2_io_hit(address)) { ps2_io_write(address, value, 2u); return; }
    if (address == CACHE_CTRL) { cache_ctrl = value; return; }
    if (bios_rom_hit(address) || exp1_hit(address)) return;
    memory_unimplemented(address, 2u, 1, value);
}

void psx_write_word(uint32_t address, uint32_t value)
{
    uint32_t off;
    if (ps2_ram_hit(address)) { ps2_ram_set32(address, value); return; }
    if (scratchpad_hit(address, &off)) {
        *(ps2_u32a *)&scratchpad[off & ~3u] = value;
        return;
    }
    if (ps2_io_hit(address)) { ps2_io_write(address, value, 4u); return; }
    if (address == CACHE_CTRL) { cache_ctrl = value; return; }
    if (bios_rom_hit(address) || exp1_hit(address)) return;
    memory_unimplemented(address, 4u, 1, value);
}

/* Usadas pelo código gerado quando o inline não se aplica. */
uint8_t psx_cyc_load_byte(CPUState *cpu, uint32_t address, uint32_t rt,
                          uint32_t reg_mask)
{
    (void)cpu; (void)rt; (void)reg_mask;
    return psx_read_byte(address);
}

uint32_t psx_cyc_lwc2_read(CPUState *cpu, uint32_t address)
{
    (void)cpu;
    return psx_read_word(address);
}
