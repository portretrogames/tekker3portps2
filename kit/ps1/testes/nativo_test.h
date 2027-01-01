/* nativo_test.h — tabela das rotinas a conferir (gerada por ps1/ferramentas/nativo_teste.py). Licença: MIT. */
#ifndef NATIVO_TEST_H
#define NATIVO_TEST_H
#include <stdint.h>
#include "cpu_state.h"

typedef struct { uint32_t ini, fim; const uint32_t *cod; } NtFaixa;    /* fim = última instrução */
typedef struct {
    const char *nome;
    void (*fn)(CPUState *);         /* rotina folha; NULL = região (entra por ps2_nat_regiao) */
    const NtFaixa *faixas;
    unsigned n;
    const uint32_t *entradas;       /* região: os endereços por onde se pode entrar nela */
    unsigned n_entradas;
} NtRotina;
extern const NtRotina nt_rotinas[];
extern const unsigned nt_n;
#endif
