// SPDX-License-Identifier: MIT
// Filmes .STR (logo da Konami, abertura, finais): entrega os setores de vídeo
// ao anel de streaming do libcd (StSetRing/StGetNext/StFreeRing, decomp do
// PsyZ), que no PS1 é enchido pela interrupção do CD, um setor por vez
// (StCdInterrupt). Aqui não há interrupção: o leitor do disco (ps2_xa.c, modo
// vídeo) traz os setores adiantados e o StGetNext (patch) chama
// Ps2Filme_Bombear, que põe no anel os que "já chegaram" no ritmo do CD em
// velocidade dupla (150 setores/s, contados do 1º setor do filme): o filme
// anda no tempo certo, junto com o áudio XA, que toca do mesmo trecho.
//
// Empurrar() é o caminho de emulação do StCdInterrupt (StEmu_Addr: setores
// copiados da memória) do libcd do PS1 (decomp/src/libcd/c_011.c), sem os
// registradores do CD e da DMA. Diferenças: com o anel cheio o PS1 joga o
// setor fora (e o quadro se perde); aqui ele espera a próxima chamada. E o
// número de setores do quadro é conferido (o PS1 confia no disco): quadro que
// não cabe no anel é jogado fora, em vez de escrever além dele.
#include <psyz.h>
#include <libcd.h>
#include <string.h>
#include "psyz/os.h"
#include "psyz_ps2.h"

// libcd_stream.h (decomp do PsyZ)
extern StHEADER* StRingAddr;
extern volatile s32 StRingSize;
extern s32 StRingIdx1, StRingIdx2;
extern s32 Stframe_no, StEndFrame, StStartFrame, StSTART_FLAG;
extern s32 StCHANNEL, CChannel;
extern s16 Stsector_offset;
extern void (*StFunc2)(void);
void data_ready_callback(void);
int init_ring_status(s32 start, u32 count);

int g_Ps2CdFilme; // ps2_interno.h

#define DADOS_QUADRO (0x3F * sizeof(StHEADER)) // 2016 bytes de imagem por setor
#define US_POR_SETOR (1000000u / 150u)        // CD em velocidade dupla

static u32 ultimo_quadro_us; // último quadro completo posto no anel
static u32 quadro_n;         // nº de setores do quadro em montagem

// Joga fora o quadro em montagem (se houver: Stsector_offset > 0 setores dele
// já estão no anel a partir de StRingIdx2). Entre quadros não mexe no anel:
// ali [StRingIdx2, StRingIdx1) é o quadro anterior, completo, com o jogo.
static void DescartarQuadro(void) {
    if (Stsector_offset > 0) {
        init_ring_status(StRingIdx2, StRingIdx1 - StRingIdx2);
        StRingIdx1 = StRingIdx2;
    }
    Stframe_no = 0;
    Stsector_offset = 0;
}

// Um setor (os 2048 bytes de dados: StHEADER + imagem). 1 = usado (ou jogado
// fora, como no PS1: outro canal, fora de ordem, depois do fim); 0 = o anel
// está cheio: tentar de novo depois.
static int Empurrar(const u8* d, int abs) {
    u16* h;
    if (!StRingAddr || StRingSize < 2) {
        return 1; // sem anel (StSetRing): nada a fazer
    }
    if (StRingIdx1 < 0 || StRingIdx1 >= StRingSize) {
        DescartarQuadro(); // não deveria acontecer (ver o nSectors abaixo)
        if (StRingIdx1 < 0 || StRingIdx1 >= StRingSize) {
            return 1;
        }
    }
    h = (u16*)&StRingAddr[StRingIdx1];
    if (h[0] != 0) {
        return 0; // ainda ocupado pelo jogo
    }
    memcpy(h, d, sizeof(StHEADER));
    CdIntToPos(abs, &((StHEADER*)h)->loc);
    if (StSTART_FLAG == 1 && StStartFrame != 0) {
        if ((u32)StStartFrame != *(u32*)&h[4]) {
            h[0] = 0;
            return 1;
        }
        StSTART_FLAG = 0;
    }
    if (h[0] != 0x160 || ((h[1] >> 10) & 0x1F) != (u32)CChannel) {
        h[0] = 0;
        return 1;
    }
    if (Stsector_offset != (s16)h[2] ||
        (Stframe_no != 0 && (u32)Stframe_no != *(u32*)&h[4])) {
        // fora de ordem: começa o quadro de novo (como no PS1)
        Stframe_no = 0;
        Stsector_offset = 0;
        init_ring_status(StRingIdx2, StRingIdx1 - StRingIdx2);
        StRingIdx1 = StRingIdx2;
        h[0] = 0;
        return 1;
    }
    // nº de setores: cabe no anel e é o mesmo em todos os setores do quadro
    // (o espaço é reservado pelo 1º; assim StRingIdx1 nunca passa do fim)
    if (h[3] == 0 || h[3] >= (u32)StRingSize || h[2] >= h[3] ||
        (h[2] != 0 && h[3] != quadro_n)) {
        h[0] = 0;
        DescartarQuadro();
        return 1;
    }
    if (h[2] == 0) { // 1º setor do quadro
        Stsector_offset = 0;
        Stframe_no = *(u32*)&h[4];
        if (StEndFrame != 0 && (u32)Stframe_no >= (u32)StEndFrame) {
            Stframe_no = 0;
            init_ring_status(StRingIdx2, StRingIdx1 - StRingIdx2);
            StRingIdx1 = StRingIdx2;
            h[0] = 0;
            StSTART_FLAG = 1;
            if (StFunc2) {
                StFunc2();
            }
            return 1;
        }
        if ((u32)(StRingSize - StRingIdx1 - 1) < h[3]) {
            // o quadro não cabe até o fim do anel: volta ao começo
            if (StEndFrame == 0) {
                h[0] = 1;
                StSTART_FLAG = 1;
                if (StFunc2) {
                    StFunc2();
                }
                return 1;
            }
            if ((s16)StRingAddr->id != 0) {
                h[0] = 0;
                return 0; // o começo do anel ainda está com o jogo
            }
            h[0] = 1; // marca de volta
            memcpy(StRingAddr, h, sizeof(StHEADER));
            StRingIdx1 = 0;
            h = (u16*)StRingAddr;
        }
        StRingIdx2 = StRingIdx1;
        quadro_n = h[3];
    }
    Stsector_offset++;
    memcpy(&StRingAddr[StRingSize] + StRingIdx1 * 0x3F, d + sizeof(StHEADER),
           DADOS_QUADRO);
    h[0] = 3;
    StRingIdx1++;
    if (h[3] - 1 == h[2]) { // último setor: o quadro está pronto
        Stsector_offset = 0;
        Stframe_no = 0;
        CChannel = StCHANNEL;
        data_ready_callback(); // id 2 no 1º setor: StGetNext entrega
        ultimo_quadro_us = Psyz_OsNowUs();
    }
    return 1;
}

static u8 setor[2048];
static int tem, setor_abs, inicio_abs;
static unsigned ger = ~0u;
static u32 inicio_us;

void Ps2Filme_Bombear(void) {
    unsigned g;
    if (tem && Ps2Xa_Geracao() != ger) {
        tem = 0; // o setor guardado era do filme anterior
    }
    // poucos setores por chamada: o StGetNext é chamado em laço apertado
    for (int n = 0; n < 4; n++) {
        if (!tem) {
            int r = Ps2Xa_ProximoVideo(setor, &setor_abs, &g);
            if (r <= 0) {
                return;
            }
            if (g != ger) { // filme novo: o relógio começa no 1º setor
                ger = g;
                inicio_abs = -1;
            }
            tem = 1;
            if (inicio_abs < 0) {
                inicio_abs = setor_abs;
                inicio_us = Psyz_OsNowUs();
            }
        }
        if (setor_abs > inicio_abs &&
            Psyz_OsNowUs() - inicio_us <
                (u32)(setor_abs - inicio_abs) * US_POR_SETOR) {
            return; // ainda não "chegou" do CD
        }
        if (!Empurrar(setor, setor_abs)) {
            return;
        }
        tem = 0;
    }
}

void Ps2Filme_Comecar(void) { ultimo_quadro_us = Psyz_OsNowUs(); }

unsigned Ps2Filme_SemQuadroMs(void) {
    return (Psyz_OsNowUs() - ultimo_quadro_us) / 1000u;
}
