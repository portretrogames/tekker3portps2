/*
 * nativo_test_janela.h — no nativo_test (PC), troca o ps1/janela.h: cada leitura e escrita da rotina nativa
 * passa por nt_mem(), que confere com o que a rotina original fez. Entra com "gcc -include" antes de tudo.
 * Licença: MIT.
 */
#ifndef PS2_JANELA_H
#define PS2_JANELA_H
#include <stdint.h>
/* tipo: tamanho em bytes (1, 2, 4); +16 = escrita */
uint32_t nt_mem(unsigned tipo, uint32_t a, uint32_t v);
static inline uint32_t ps2_jan_rd32(uint32_t a)  { return nt_mem(4u, a, 0u); }
static inline uint32_t ps2_jan_rd16(uint32_t a)  { return nt_mem(2u, a, 0u); }
static inline uint32_t ps2_jan_rd16s(uint32_t a) { return (uint32_t)(int32_t)(int16_t)nt_mem(2u, a, 0u); }
static inline uint32_t ps2_jan_rd8(uint32_t a)   { return nt_mem(1u, a, 0u); }
static inline uint32_t ps2_jan_rd8s(uint32_t a)  { return (uint32_t)(int32_t)(int8_t)nt_mem(1u, a, 0u); }
static inline void ps2_jan_wr32(uint32_t a, uint32_t v) { (void)nt_mem(20u, a, v); }
static inline void ps2_jan_wr16(uint32_t a, uint16_t v) { (void)nt_mem(18u, a, v); }
static inline void ps2_jan_wr8(uint32_t a, uint8_t v)   { (void)nt_mem(17u, a, v); }
#endif
