/*
 * kit/som_spu1.h — SPU do PS1 na SPU2 (implementado em src/som.c).
 * Usado pela camada ps1/ (ps1/spu.c, Tekken 3) e, desde a 0.23.0, também direto
 * por port que não usa a ps1/ (Castlevania SOTN: ps2/psyz_ps2/ps2_spu2.c, por
 * causa da licença). Fica fora do kit/som.h: é coisa de port de PS1, não de
 * todo port. Com reverberação desde a 0.23.0 (ver iop/audsrv/src/ps1spu.c).
 */
#ifndef KIT_SOM_SPU1_H
#define KIT_SOM_SPU1_H
#include <stdint.h>

/* SPU do PS1 tocada na SPU2 (0.3.0): pacotes de comandos (formato em
 * kit/iop/audsrv/src/ps1spu.c) por um canal RPC próprio, sem esperar. Um
 * pacote por vez; a resposta traz o ENDX e o ENVX das 24 vozes depois dele.
 * Depende de kit_som_iniciar(). Usa o canal 0 de transferência da SPU2, o
 * mesmo do ADPCM do audsrv (audsrv_load_adpcm...): não use os dois juntos. */
#define KIT_SPU1_PALAVRAS 4096u        /* palavras de 32 bits por pacote (16 KB) */
#define KIT_SPU1_DADOS_MAX 8192u       /* bytes num bloco de dados (2<<28): o IOP copia
                                        * num buffer deste tamanho e, se passar, joga
                                        * fora o resto do pacote */
typedef struct {
    uint32_t endx;                     /* bit n = voz n terminou */
    uint16_t envx[24];                 /* envelope atual de cada voz */
    uint32_t pacotes;                  /* pacotes tratados pelo IOP */
    uint32_t erros;                    /* blocos de amostras que a SPU2 recusou (total) */
} kit_spu1_resposta;
int kit_spu1_pronto(void);
/* 1 = o pacote anterior ainda não voltou */
int kit_spu1_ocupado(void);
/* Manda p[0..palavras) (1 a KIT_SPU1_PALAVRAS; mais que isso é recusado).
 * 0 se ocupado, sem som ou tamanho inválido. */
int kit_spu1_enviar(const uint32_t *p, unsigned palavras);
/* Espera o pacote em voo voltar (até ~1 s). */
void kit_spu1_esperar(void);
/* Copia a resposta mais nova; 1 se chegou uma desde a última chamada. */
int kit_spu1_resposta_nova(kit_spu1_resposta *r);

#endif
