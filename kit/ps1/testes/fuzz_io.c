/* Fuzz do kit/ps1 no PC: leituras e escritas sorteadas nos registradores de E/S do PS1 (o que um jogo novo
 * pode fazer), com ASan e UBSan. Não confere resultado: procura acesso fora de vetor, divisão por zero,
 * deslocamento inválido e laço sem fim. Uso: fuzz_io SEMENTE PASSOS */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "../memory.h"
#include "../io.h"
#include "../ram.h"
#include "../gpu.h"
#include "../mdec.h"
#include "../cdrom.h"
#include "../bios_hle.h"

static clock_t ticks;
clock_t relogio_teste(void) { return ticks; }
void ps2_video_vblank(void) {}
static uint32_t s;
static uint32_t rnd(void) { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }

int main(int argc, char **argv)
{
    CPUState c; unsigned long i, n = argc > 2 ? strtoul(argv[2], 0, 0) : 1000000ul;
    static const uint32_t bases[] = { 0x1F801000u, 0x1F801040u, 0x1F801070u, 0x1F801080u, 0x1F8010F0u, 0x1F801100u,
        0x1F801800u, 0x1F801810u, 0x1F801820u, 0x1F801C00u, 0x1F801D80u, 0x1F802000u };
    static const unsigned tam[] = { 0x40, 0x20, 0x10, 0x70, 0x10, 0x30, 4, 8, 8, 0x200, 0x80, 0x80 };
    s = argc > 1 ? (uint32_t)strtoul(argv[1], 0, 0) : 1u; if (!s) s = 1;
    memset(&c, 0, sizeof c);
    ps2_memory_init(&c);
    ps2_gpu_gp0(0xE3000000u); ps2_gpu_gp0(0xE4000000u | 1023u | (511u << 10));   /* área de desenho: a VRAM inteira */
    for (i = 0; i < n; i++) {
        uint32_t r = rnd(), k = r % 12u, a = bases[k] + (rnd() % tam[k]), v = rnd();
        unsigned w = 1u << (rnd() % 3u);
        switch ((r >> 8) % 16u) {
        case 0: case 1: case 2: case 3: case 4: (void)psx_read_word(a & ~3u); break;
        case 5: (void)psx_read_half(a & ~1u); (void)psx_read_byte(a); break;
        case 6: case 7: case 8: case 9:
            /* BCR: DMA curto e sempre a palavra inteira (um DMA sorteado de 1 GB leva minutos, como levaria no PS1) */
            if (a >= 0x1F801080u && a < 0x1F8010F0u && (a & 0xCu) == 4u) { v &= 0x0007003Fu; w = 4; }
            if (w == 4) psx_write_word(a & ~3u, (rnd() & 3u) ? v : (v & 0x0FFF0FFFu)); else if (w == 2) psx_write_half(a & ~1u, (uint16_t)v); else psx_write_byte(a, (uint8_t)v);
            break;
        case 10: ps2_gpu_gp0(v); break;                                      /* comando qualquer */
        case 11: ps2_gpu_gp0((v & 0x00FFFFFFu) | ((0x20u + (rnd() % 0x60u)) << 24)); break;   /* primitiva */
        case 12: ps2_gpu_gp1(((rnd() % 0x12u) << 24) | (v & 0xFFFFFFu)); break;
        case 13: psx_write_word(rnd() & 0x1FFFFCu, v); break;                /* RAM: listas de DMA sorteadas */
        case 14: ticks += rnd() % 40u; ps2_timers_poll(); ps2_dma_poll(); ps2_cdrom_update(rnd() % 100000u); break;
        default:
            if ((rnd() & 63u) == 0u) { ps2_gpu_vblank(); (void)ps2_gpu_read(); }
            else if ((rnd() & 15u) == 0u) ps2_gpu_gp0(((0xE1u + (rnd() % 6u)) << 24) | (v & 0xFFFFFFu));   /* página, janela, área, deslocamento, máscara */
            break;
        }
    }
    printf("fuzz_io: semente %s, %lu passos sem erro\n", argc > 1 ? argv[1] : "1", n);
    return 0;
}
