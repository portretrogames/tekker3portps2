/* c_mips_tipos.h — nomes que o rascunho do m2c usa, com o significado certo (kit 0.68.0; código nosso, MIT).
 * O m2c_macros.h que vem com ele devolve 0 em vários: o C compila calado e sai errado. Só o compara_c_mips.py usa. */
typedef signed char s8; typedef unsigned char u8; typedef short s16; typedef unsigned short u16;
typedef int s32; typedef unsigned int u32; typedef long long s64; typedef unsigned long long u64; typedef float f32; typedef double f64;
typedef signed char int8_t; typedef unsigned char uint8_t; typedef short int16_t; typedef unsigned short uint16_t;
typedef int int32_t; typedef unsigned int uint32_t;
typedef s32 M2C_UNK; typedef s8 M2C_UNK8; typedef s16 M2C_UNK16; typedef s32 M2C_UNK32; typedef s64 M2C_UNK64;
#define NULL ((void *)0)
struct kit_solto { s32 v; } __attribute__((packed));
#define M2C_FIELD(p, tipo, desl) (*(tipo)((s8 *)(p) + (desl)))
#define M2C_BITWISE(tipo, e) ((tipo)(e))
#define M2C_UNALIGNED32(e) (((struct kit_solto *)&(e))->v)
#define MULT_HI(a, b) ((s32)(((s64)(s32)(a) * (s32)(b)) >> 32))
#define MULTU_HI(a, b) ((u32)(((u64)(u32)(a) * (u32)(b)) >> 32))
#define M2C_BREAK() __builtin_trap()
#define M2C_TRAP_IF(c) do { if (c) __builtin_trap(); } while (0)
#define M2C_MEMCPY_ALIGNED __builtin_memcpy
#define M2C_MEMCPY_UNALIGNED __builtin_memcpy
#define M2C_STRUCT_COPY __builtin_memcpy
/* M2C_ERROR fica sem definição de propósito: função que o m2c não traduziu não compila */
