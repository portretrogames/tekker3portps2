/*
 * psyq.h — camada Psy-Q nativa da camada ps1/ (kit 0.42.0; 0.43.0: LIBGTE de matrizes e LIBGPU).
 *
 * O modelo da Capcom (Mega Man X Collection): a troca é feita no nível da
 * biblioteca. Funções da Psy-Q (a biblioteca da Sony que todo jogo de PS1
 * linka) que o rg_psyq reconhece no executável deixam de rodar o código
 * recompilado e rodam uma versão em C do kit, a mesma em todos os jogos.
 *
 * Ligação: tools/psyq.txt do port ("ENDERECO NOME", gerado por
 * kit/ps1/ferramentas/psyq_lista.py) -> transformar_gerado.py põe no começo da
 * função recompilada:
 *     if (cpu->pc == 0u && ps2_psyq_NOME(cpu)) return;
 * Cada função faz o que a original faz (memória, GTE, v0 e os registradores
 * que ela deixa definidos) e volta para o ra (cpu->pc = ra, devolve 1).
 * Conferência: kit/ps1/testes/psyq_test.c roda a original (interpretada a
 * partir dos bytes do EXE do jogo) e a nativa com as mesmas entradas.
 *
 * Licença: MIT (escrito para o kit; ver ps1/README.md).
 */
#ifndef PS2_PSYQ_H
#define PS2_PSYQ_H

#include "cpu_state.h"

typedef int (*Ps2PsyqFn)(CPUState *cpu);

typedef struct {
    const char *nome;
    Ps2PsyqFn   fn;
    /* registradores que a nativa NÃO reproduz (temporários que o chamador
     * não pode usar depois da chamada, pela convenção da MIPS): bit n = $n */
    uint32_t    livres;
} Ps2Psyq;

/* LIBC2 (Tekken 3; nos jogos com LIBC.LIB elas vão para a BIOS, bios_hle.c) */
int ps2_psyq_memset(CPUState *cpu);
int ps2_psyq_bzero(CPUState *cpu);
int ps2_psyq_memcpy(CPUState *cpu);
int ps2_psyq_strlen(CPUState *cpu);
int ps2_psyq_strcpy(CPUState *cpu);
int ps2_psyq_strcmp(CPUState *cpu);
int ps2_psyq_strncmp(CPUState *cpu);
/* LIBGTE */
int ps2_psyq_SetRotMatrix(CPUState *cpu);
int ps2_psyq_SetTransMatrix(CPUState *cpu);
int ps2_psyq_SetGeomOffset(CPUState *cpu);
int ps2_psyq_RotTransPers(CPUState *cpu);
/* kit 0.43: LIBGTE (matrizes) e LIBGPU (primitivas na RAM, ClearOTag) */
int ps2_psyq_SetLightMatrix(CPUState *cpu);
int ps2_psyq_SetColorMatrix(CPUState *cpu);
int ps2_psyq_SetBackColor(CPUState *cpu);
int ps2_psyq_SetFarColor(CPUState *cpu);
int ps2_psyq_ReadLightMatrix(CPUState *cpu);
int ps2_psyq_MulMatrix0(CPUState *cpu);
int ps2_psyq_MulMatrix(CPUState *cpu);
int ps2_psyq_MulMatrix2(CPUState *cpu);
int ps2_psyq_ApplyMatrix(CPUState *cpu);
int ps2_psyq_ApplyRotMatrix(CPUState *cpu);
int ps2_psyq_RotTrans(CPUState *cpu);
int ps2_psyq_NormalClip(CPUState *cpu);
int ps2_psyq_TransMatrix(CPUState *cpu);
int ps2_psyq_TransposeMatrix(CPUState *cpu);
int ps2_psyq_ScaleMatrix(CPUState *cpu);
int ps2_psyq_GetTPage(CPUState *cpu);
int ps2_psyq_GetClut(CPUState *cpu);
int ps2_psyq_NextPrim(CPUState *cpu);
int ps2_psyq_IsEndPrim(CPUState *cpu);
int ps2_psyq_TermPrim(CPUState *cpu);
int ps2_psyq_CatPrim(CPUState *cpu);
int ps2_psyq_AddPrim(CPUState *cpu);
int ps2_psyq_AddPrims(CPUState *cpu);
int ps2_psyq_SetSemiTrans(CPUState *cpu);
int ps2_psyq_SetShadeTex(CPUState *cpu);
int ps2_psyq_SetPolyF3(CPUState *cpu);
int ps2_psyq_SetPolyFT3(CPUState *cpu);
int ps2_psyq_SetPolyG3(CPUState *cpu);
int ps2_psyq_SetPolyGT3(CPUState *cpu);
int ps2_psyq_SetPolyF4(CPUState *cpu);
int ps2_psyq_SetPolyFT4(CPUState *cpu);
int ps2_psyq_SetPolyG4(CPUState *cpu);
int ps2_psyq_SetPolyGT4(CPUState *cpu);
int ps2_psyq_SetSprt8(CPUState *cpu);
int ps2_psyq_SetSprt16(CPUState *cpu);
int ps2_psyq_SetSprt(CPUState *cpu);
int ps2_psyq_SetTile1(CPUState *cpu);
int ps2_psyq_SetTile8(CPUState *cpu);
int ps2_psyq_SetTile16(CPUState *cpu);
int ps2_psyq_SetTile(CPUState *cpu);
int ps2_psyq_SetLineF2(CPUState *cpu);
int ps2_psyq_SetLineG2(CPUState *cpu);
int ps2_psyq_SetLineF3(CPUState *cpu);
int ps2_psyq_SetLineG3(CPUState *cpu);
int ps2_psyq_SetLineF4(CPUState *cpu);
int ps2_psyq_SetLineG4(CPUState *cpu);
int ps2_psyq_ClearOTag(CPUState *cpu);
/* kit 0.61 */
int ps2_psyq_SetVertex0(CPUState *cpu);
int ps2_psyq_SetVertex1(CPUState *cpu);
int ps2_psyq_SetVertex2(CPUState *cpu);
int ps2_psyq_AverageSZ3(CPUState *cpu);
int ps2_psyq_SetBlockFill(CPUState *cpu);
int ps2_psyq_SetRGBfifo(CPUState *cpu);
int ps2_psyq_SetIR123(CPUState *cpu);
int ps2_psyq_SetSZfifo3(CPUState *cpu);
int ps2_psyq_SetSXSYfifo(CPUState *cpu);
int ps2_psyq_SetRii(CPUState *cpu);
int ps2_psyq_SetMAC123(CPUState *cpu);
int ps2_psyq_SetSZfifo4(CPUState *cpu);
int ps2_psyq_DpqColor(CPUState *cpu);
int ps2_psyq_NormalColor(CPUState *cpu);
int ps2_psyq_AverageSZ4(CPUState *cpu);
int ps2_psyq_ReadSZfifo3(CPUState *cpu);
int ps2_psyq_SetVertexTri(CPUState *cpu);
int ps2_psyq_ReadSZfifo4(CPUState *cpu);
int ps2_psyq_NormalColorCol(CPUState *cpu);
int ps2_psyq_AverageZ3(CPUState *cpu);
int ps2_psyq_LocalLight(CPUState *cpu);
int ps2_psyq_NormalColorDpq(CPUState *cpu);
int ps2_psyq_ColorCol(CPUState *cpu);
int ps2_psyq_ColorDpq(CPUState *cpu);
int ps2_psyq_Square0(CPUState *cpu);
int ps2_psyq_AverageZ4(CPUState *cpu);
int ps2_psyq_RotTransSV(CPUState *cpu);
int ps2_psyq_NormalColor3(CPUState *cpu);
int ps2_psyq_RotAverageNclip3_nom(CPUState *cpu);
int ps2_psyq_ReadColorMatrix(CPUState *cpu);
int ps2_psyq_ReadRotMatrix(CPUState *cpu);
int ps2_psyq_RotTransPers3(CPUState *cpu);
int ps2_psyq_RotAverage3(CPUState *cpu);
int ps2_psyq_SetDrawStp(CPUState *cpu);
int ps2_psyq_SetPriority(CPUState *cpu);
int ps2_psyq_SetDefDispEnv(CPUState *cpu);
int ps2_psyq_NormalColorCol3(CPUState *cpu);
int ps2_psyq_RotAverage4(CPUState *cpu);
int ps2_psyq_MulRotMatrix0(CPUState *cpu);
int ps2_psyq_SetMulMatrix(CPUState *cpu);
/* kit 0.62 */
int ps2_psyq_SetDrawTPage(CPUState *cpu);
int ps2_psyq_ReadGeomOffset(CPUState *cpu);
int ps2_psyq_NormalColorDpq3(CPUState *cpu);
int ps2_psyq_RotColorDpq(CPUState *cpu);
int ps2_psyq_ApplyMatrixSV(CPUState *cpu);
int ps2_psyq_SetMulRotMatrix(CPUState *cpu);
/* kit 0.63 */
int ps2_psyq_bcopy(CPUState *cpu);
int ps2_psyq_MulRotMatrix(CPUState *cpu);
/* kit 0.64 */
int ps2_psyq_memchr(CPUState *cpu);
int ps2_psyq_memmove(CPUState *cpu);
int ps2_psyq_strncpy(CPUState *cpu);
int ps2_psyq_MargePrim(CPUState *cpu);
int ps2_psyq_SetDrawMove(CPUState *cpu);
int ps2_psyq_GetDrawEnv(CPUState *cpu);
int ps2_psyq_get_cs(CPUState *cpu);
int ps2_psyq_get_ofs(CPUState *cpu);
int ps2_psyq_get_tw(CPUState *cpu);
int ps2_psyq_gte_scale_matrix(CPUState *cpu);
int ps2_psyq_ScaleMatrixL(CPUState *cpu);
int ps2_psyq_RotMatrixX(CPUState *cpu);
int ps2_psyq_RotMatrixZ(CPUState *cpu);
int ps2_psyq_RotTransPersN(CPUState *cpu);
int ps2_psyq_SetIR0(CPUState *cpu);
int ps2_psyq_SetData32(CPUState *cpu);
int ps2_psyq_SetDQA(CPUState *cpu);
int ps2_psyq_SetDQB(CPUState *cpu);
int ps2_psyq_NormalClipS(CPUState *cpu);
int ps2_psyq_toupper(CPUState *cpu);
int ps2_psyq_tolower(CPUState *cpu);
int ps2_psyq_mem2mem(CPUState *cpu);
int ps2_psyq_parcpy(CPUState *cpu);
int ps2_psyq_rescpy(CPUState *cpu);
int ps2_psyq_CdPosToInt(CPUState *cpu);
int ps2_psyq_CdIntToPos(CPUState *cpu);
int ps2_psyq_SetDrawLoad(CPUState *cpu);
int ps2_psyq_SetDrawMode(CPUState *cpu);
int ps2_psyq_get_mode(CPUState *cpu);
int ps2_psyq_get_ce(CPUState *cpu);
int ps2_psyq_gte_read_lc(CPUState *cpu);
int ps2_psyq_ColorMatCol(CPUState *cpu);
int ps2_psyq_RotTransPers4(CPUState *cpu);
int ps2_psyq_RotAverageNclip3(CPUState *cpu);
int ps2_psyq_RotAverageNclip4(CPUState *cpu);
int ps2_psyq_RotAverageNclipColorCol3(CPUState *cpu);
int ps2_psyq_ApplyRotMatrixLV(CPUState *cpu);
int ps2_psyq_ApplyMatrixLV(CPUState *cpu);
int ps2_psyq_gte_apply_matrixl(CPUState *cpu);
int ps2_psyq_gte_apply_matrixll(CPUState *cpu);
int ps2_psyq_CompMatrix(CPUState *cpu);
int ps2_psyq_gteMIMefunc(CPUState *cpu);
int ps2_psyq_SquareRoot0(CPUState *cpu);
int ps2_psyq_SquareRoot12(CPUState *cpu);
int ps2_psyq_InvSquareRoot(CPUState *cpu);
int ps2_psyq_sin_1(CPUState *cpu);
int ps2_psyq_rcos(CPUState *cpu);
int ps2_psyq_catan(CPUState *cpu);
int ps2_psyq_csincos(CPUState *cpu);
int ps2_psyq_RotMatrixY(CPUState *cpu);
int ps2_psyq_RotMatrix(CPUState *cpu);
int ps2_psyq_RotMatrixYXZ(CPUState *cpu);
int ps2_psyq_RotMatrixZYX(CPUState *cpu);
int ps2_psyq_RotMatrixZXY(CPUState *cpu);
int ps2_psyq_RotMatrix_gte(CPUState *cpu);
int ps2_psyq_RotMatrixZYX_gte(CPUState *cpu);
int ps2_psyq_RotMatrixYXZ_gte(CPUState *cpu);
int ps2_psyq__spu_2pitch(CPUState *cpu);
int ps2_psyq__spu_note2pitch(CPUState *cpu);
int ps2_psyq__spu_pitch2note(CPUState *cpu);
int ps2_psyq__SsUtResolveADSR(CPUState *cpu);
int ps2_psyq__SsUtBuildADSR(CPUState *cpu);
/* endereço da função chamada (posto pelo transformar_gerado.py antes da chamada) */
extern uint32_t ps2_psyq_ende;

extern const Ps2Psyq ps2_psyq_tabela[];
extern const unsigned ps2_psyq_n;

#endif
