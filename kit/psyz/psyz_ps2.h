// SPDX-License-Identifier: MIT
// psyz_ps2.h — globais e funções do backend PS2 da PsyZ (camada psyz/ do kit,
// 0.34.0; veio do port do SOTN, ps2/psyz_ps2/ps2_interno.h). Só C puro: é
// incluído tanto pelos arquivos com headers da PsyZ quanto pelos com headers
// do ps2sdk (ps2_os.c, ps2_tela.c).
//
// No fim inclui o "jogo_psyz.h" do port: os ganchos que esta camada chama e o
// jogo fornece (telas, trapaças, memory card, log, vigia...). Ver README.md.
#ifndef PSYZ_PS2_H
#define PSYZ_PS2_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h> // FILE (Ps2Iso_Abrir)

#define PS2_CAMINHO_MAX 256

// ps2_gpu.c: VSyncs do jogo desde o boot (o controle automático usa)
extern unsigned int g_Ps2QuadrosTotal;
// build AUTO_START: grava a VRAM (sombra) num arquivo (roteiro "V", ps2_resto.c)
void Ps2Gpu_DespejarVram(const char* nome);
// ps2_gpu.c: a tela do PS2 pronta (o InitPlatform da PsyZ; sem efeito na 2ª vez)
void Ps2Gpu_IniciarTela(void);
void Ps2Gpu_Tela(char* s, size_t n); // área mostrada e contagens (vigia)

// ps2_tela.c (gsKit): tela do PS2 e VBlank de verdade
// Modos: as telas (AJUSTES) no 480i de 448 linhas; o jogo em 240p ou 480p
// (16:9 com faixas pretas só no 480p); o 480i com o quadro do 240p é só do
// teste da bancada (kit/teste_video.h)
enum { PS2_TELA_MENU = 0, PS2_TELA_240P = 1, PS2_TELA_480P = 2, PS2_TELA_480I_240 = 3 };
// Abre o modo (a 1ª vez também o DMA e o VBlank). Só antes de IniciarDesenho.
int Ps2Tela_AbrirModo(int modo, int larga); // 0 = ok
int Ps2Tela_Modo(void);
// sombra: VRAM do PS1 na RAM (fonte das texturas de 4/8 bits do gs_render)
// usar_gs 0: só a tela (desenho por software); 1: também a VRAM no GS.
// Depois dele o modo não muda mais (a memória do GS fica repartida).
int Ps2Tela_IniciarDesenho(const unsigned short* sombra, int usar_gs); // 0 = ok
void Ps2Tela_Larga(int larga); // 16:9 com faixas pretas (no 480p; senão 4:3)
int Ps2Tela_EhLarga(void);
unsigned int Ps2Tela_VBlanks(void); // VBlanks desde a 1ª Ps2Tela_AbrirModo
// mostra o retângulo (x, y, w, h) da VRAM do PS1 (1024x512, 16 bits) na tela
// inteira; vram NULL = tela preta. cor24: a área é de 24 bits (vídeos)
void Ps2Tela_Mostrar(const unsigned short* vram, int x, int y, int w, int h,
                     int cor24);
// mostra direto da VRAM do PS1 guardada no GS (desenho pelo gs_render)
void Ps2Tela_MostrarGs(int x, int y, int w, int h);
int Ps2Tela_TemVBlank(void); // 1 = interrupção de VBlank instalada
// quadro 0x00RRGGBB das telas do kit, brilho 0..128, na tela inteira
void Ps2Tela_MostrarRgb(const uint32_t* q, int w, int h, int brilho);
// buffer fixo de 320x224 para as telas do kit (o da textura); mostrar com
// Ps2Tela_MostrarRgb, que converte no lugar
uint32_t* Ps2Tela_QuadroRgb(void);

// Taxa da saída de som (audsrv). Uma só para o jogo (ps2_som.c) e as telas do
// kit: o kit_som_iniciar só vale na primeira chamada.
#define PS2_SOM_HZ 48000u

// ps2_som.c: som (SPU da PsyZ -> audsrv), thread acordada a cada VBlank
int Ps2Som_Iniciar(void); // 1 = som ligado
void Ps2Som_Travar(void); // recursiva (Psyz_AudioLock)
void Ps2Som_Destravar(void);
void Ps2Som_Pausar(int pausado);
extern volatile int g_Ps2SomThread; // -1 = sem thread
// estatísticas desde a chamada anterior (zeradas a cada leitura, menos fila
// e ajuste, que são o último valor)
typedef struct {
    unsigned us, spu_us;    // tempo na thread e só na SPU da PsyZ
    unsigned acordou;       // vezes que a thread trabalhou
    unsigned quadros;       // quadros de 48 kHz gerados
    unsigned descartado;    // quadros jogados fora (anel cheio ou atraso grande)
    unsigned ocupado;       // VBlanks com o envio anterior ainda em voo
    unsigned dif;           // quadros com esquerda != direita (estéreo de fato)
    unsigned fila;          // fila do IOP + anel na última conferência
    unsigned silencio;      // quadros de silêncio repostos (fila quase vazia)
    int ajuste;             // quadros a mais/menos por VBlank (malha fechada)
    int spu2;               // 1 = SPU do PS1 na SPU2 (ps2_spu2.c)
    unsigned spu2_pacotes, spu2_bytes, spu2_regs; // mandados ao IOP
    unsigned spu2_ressinc, spu2_fila; // ressincronizações (total), itens na fila
} Ps2SomEst;
void Ps2Som_Estatisticas(Ps2SomEst* e);
// ps2_spu2.c: SPU do PS1 no chip de som do PS2 (SPU_SOFT=1 desliga)
int Ps2Spu2_Iniciar(void);
int Ps2Spu2_Ativa(void);
void Ps2Spu2_Enviar(void); // thread de som, a cada VBlank
void Ps2Spu2_Estatisticas(unsigned* pacotes, unsigned* bytes, unsigned* regs,
                          unsigned* ressinc, unsigned* fila_agora);

// ps2_xa.c: música XA lida adiantada numa thread (o libcd da PsyZ, patch, usa)
int Ps2Xa_Iniciar(int prioridade); // 1 = thread criada (chamado pelo ps2_som.c)
int Ps2Xa_Pronto(void);
// pede os setores do canal (filtro: CdlModeSF ligado) a partir de setor_arq
// (setor dentro do arquivo) = setor_abs (do disco)
// filme = 1: modo vídeo (.STR): lê todos os setores e guarda também os de
// vídeo (Ps2Xa_ProximoVideo)
void Ps2Xa_Comecar(const char* caminho, long setor_arq, int setor_abs, int filtro,
                   int arq, int canal, int filme);
void Ps2Xa_Parar(void);
// 1 = setor copiado; 0 = ainda não chegou; -1 = parado ou fim do trecho
// (outro canal); -2 = fim do arquivo ou erro de leitura
int Ps2Xa_Proximo(unsigned char* setor, int* setor_abs);
// modo vídeo: próximo setor de vídeo (os 2048 bytes de dados) em ordem. 1 =
// copiado; 0 = ainda não chegou; -1 = parado, sem modo vídeo ou fim do arquivo.
// ger: número do pedido (muda a cada Comecar/Parar)
int Ps2Xa_ProximoVideo(unsigned char* dados, int* setor_abs, unsigned* ger);
unsigned Ps2Xa_Geracao(void);
int Ps2Xa_Thread(void); // id da thread da música, -1 sem ela
// totais desde o início (quem lê faz a diferença): setores lidos do pendrive
// e vezes que o som pediu um setor que ainda não tinha chegado
void Ps2Xa_Estatisticas(unsigned* lidos, unsigned* faltas);
// ps2_filme.c: entrega os setores de vídeo ao anel do libcd (StGetNext), no
// ritmo do disco (150 setores/s); chamado pelo StGetNext (patch da PsyZ)
void Ps2Filme_Bombear(void);
// PlayMovie: Comecar no início; SemQuadroMs = tempo desde o último quadro
// completo (leitura parada, .STR cortado: o filme acaba em vez de travar)
void Ps2Filme_Comecar(void);
unsigned Ps2Filme_SemQuadroMs(void);
extern int g_Ps2CdFilme; // CdRead2 com CdlModeStream: o próximo ReadS é filme

// ps2_iso.c: arquivos do jogo de dentro da imagem (.bin da faixa 1)
int Ps2Iso_Montar(const char* cue); // 1 = ISO9660 achado no 1º FILE do .cue
int Ps2Iso_Montado(void);
// "BIN/F_TITLE0.BIN" -> FILE* só de leitura; NULL se não existe
FILE* Ps2Iso_Abrir(const char* caminho);
unsigned Ps2Iso_Leituras(void); // idas ao pendrive (só cresce)

// ps2_modulos.c: caminho do ELF, para reler o .data dos overlays ao reabrir.
// Preenchido pelo main do port depois do chdir (ajusta caminho relativo).
extern char g_Ps2CaminhoElf[PS2_CAMINHO_MAX];
// 1 = o ELF em `caminho` é deste build (compara amostras dos .data dos
// overlays com a memória; só vale antes de abrir qualquer overlay)
int Ps2_ElfConfere(const char* caminho);
// soma do .data de cada overlay, conferida em cada releitura (chamar no boot,
// antes de abrir qualquer overlay)
void Ps2Modulos_Assinar(void);

#ifdef PS2_TRAPACAS
// edição de teste (TRAPACAS=1): botões da porta 1 como o kit lê (KIT_BOTAO_*,
// ativos em 1) e, com o menu aberto, o jogo recebe "nada apertado"
// (Psyz_PadsPoll, ps2_resto.c)
extern uint16_t g_Ps2PadTrapaca;
extern int g_Ps2PadBloqueado;
#endif

// O que esta camada chama e o port fornece (ver README.md, "O que o jogo fornece")
#include "jogo_psyz.h"

#endif
