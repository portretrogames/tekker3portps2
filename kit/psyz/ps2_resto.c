// SPDX-License-Identifier: MIT
// Backend PS2 do PsyZ, etapa 2: log, som sem saída, controle e o resto.
#include <psyz.h>
#include <psyz/audio.h>
#include <psyz/input.h>
#include <psyz/log.h>
#include <psyz/spu.h>
#include <libetc.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "kit/controle.h"
#include "kit/diagnostico.h"
#include "psyz_ps2.h"
#include "psyz/os.h" // Psyz_OsNowUs

// ---- log -------------------------------------------------------------------
// printf do EE: aparece no console do PCSX2 e no PS2Link; no sotn_log.elf vai
// para o buffer do kit/diagnostico e para sotn_log.txt no pendrive. Linha de
// ERRO grava na hora: se o jogo travar logo depois, ela já está no arquivo.
void psyz_log(unsigned int level, const char* file, unsigned int line,
              const char* func, const char* fmt, ...) {
    static const char niveis[] = "DIWE";
    va_list args;
    if (level >= sizeof(niveis) - 1) {
        return;
    }
    // uma linha inteira por chamada: cada printf no PS2 é uma ida ao IOP
    char linha[512];
    // tempo desde o boot do console (ms): mostra no log quanto cada etapa leva
    int n = snprintf(linha, sizeof(linha), "[%lu][%c][%s:%u][%s] ",
                     (unsigned long)(Psyz_OsNowUs() / 1000u), niveis[level], file, line,
                     func);
    if (n < 0) {
        n = 0;
    } else if (n >= (int)sizeof(linha) - 2) {
        n = (int)sizeof(linha) - 2;
    }
    va_start(args, fmt);
    int m = vsnprintf(linha + n, sizeof(linha) - n - 1, fmt, args);
    va_end(args);
    if (m < 0) {
        m = 0;
    }
    n += m;
    if (n > (int)sizeof(linha) - 2) {
        n = (int)sizeof(linha) - 2;
    }
    linha[n++] = '\n';
    linha[n] = '\0';
    fputs(linha, stdout);
#if defined(PS2_LOG) && defined(PS2_LOG_IMEDIATO)
    // diagnóstico de travamento (ps2_compilar.sh LOG_IMEDIATO=1): toda linha
    // vai ao pendrive na hora (~50 ms cada; o jogo fica bem mais lento), para
    // a última linha do log ser de fato a última coisa que o jogo fez
    kit_log_gravar();
#elif defined(PS2_LOG)
    // erro grava na hora, mas no máximo a cada ~0,5 s: cada gravação trava
    // ~50 ms, e um erro que se repete todo quadro congelaria o jogo
    // (um erro que ficou só no buffer sai na gravação periódica de ~10 s)
    if (level == LOG_LEVEL_E) {
        static int ja_gravou;
        static uint32_t ultimo;
        if (!ja_gravou || kit_ms_desde(ultimo) >= 500u) {
            kit_log_gravar();
            ultimo = kit_relogio();
            ja_gravou = 1;
        }
    }
#endif
}

// ---- som -------------------------------------------------------------------
// A SPU do PS1 roda em software (psyz_spu.c); a thread de som do ps2_som.c
// puxa as amostras a cada VBlank e manda ao audsrv (kit/som.h).
int Psyz_AudioInit(void) {
    static int iniciado;
    if (!iniciado) {
        Psyz_SpuInit();
        iniciado = 1;
        if (!Ps2Som_Iniciar()) {
            WARNF("ps2: sem som (ver as linhas 'som:' acima)");
        }
    }
    Ps2Som_Pausar(0); // de novo depois de um Psyz_AudioDestroy
    return 0;
}
// o jogo não chama (o PsyZ usa em testes): só cala a saída
void Psyz_AudioDestroy(void) { Ps2Som_Pausar(1); }
void Psyz_AudioPause(void) { Ps2Som_Pausar(1); }
void Psyz_AudioUnpause(void) { Ps2Som_Pausar(0); }
void Psyz_AudioLock(void) { Ps2Som_Travar(); }
void Psyz_AudioUnlock(void) { Ps2Som_Destravar(); }

// ---- controle --------------------------------------------------------------
// Controle do PS2 pelo kit (libpad, portas 1 e 2). Os botões do kit já vêm na
// ordem do protocolo do PS1 e ativos em 0: byte baixo = Select, L3, R3, Start,
// direcional; byte alto = L2, R2, L1, R1, triângulo, círculo, X, quadrado.
// Com PS2_AUTO_START, além disso, o roteiro de teste abaixo (ou START por 6
// quadros a cada 3 s) para o PCSX2 sem controle.

void MyPadInit(int mode) { (void)mode; }

#ifdef PS2_TRAPACAS
uint16_t g_Ps2PadTrapaca;
int g_Ps2PadBloqueado;
#endif

#ifdef PS2_AUTO_START
// Roteiro de teste (só no build AUTO_START): se existir "roteiro.txt" na pasta
// do ELF, ele substitui o START periódico. Cada linha: "<quadros> <botões>",
// botões = letras C B E D (cima, baixo, esquerda, direita), S (start),
// X O T Q (xis, círculo, triângulo, quadrado), Y (select), L (L3), "-" = nada;
// V (não é botão) grava a VRAM (sombra, 1024x512x16) em vram_<passo>.bin no
// começo do passo (para achar as imagens com texto da tradução).
// '#' comenta.
// Ex.: "600 -" espera 10 s; "90 E" anda para a esquerda 1,5 s.
#define ROTEIRO_MAX 1024
static struct { unsigned quadros; uint16_t botoes; uint8_t vram; } roteiro[ROTEIRO_MAX];
static int roteiro_n = -1; // -1 = ainda não lido; 0 = sem roteiro
// linha "FORTE" no roteiro: Alucard com HP 9999 e força 999 (teste dos chefes:
// o Alucard de --stage é o do começo do jogo e morre antes do fim da luta)
static int roteiro_forte;
// linha "DEUS": modo deus (invencível e HP cheio; g_Ps2Deus em ps2_interno.h,
// aplicado em src/pc/spawn_point.c), para o bot atravessar a luta inteira
static uint16_t RoteiroBotoes(unsigned quadro) {
    if (roteiro_n < 0) {
        roteiro_n = 0;
        FILE* f = fopen("roteiro.txt", "r");
        if (f) {
            char lin[128];
            while (fgets(lin, sizeof(lin), f)) {
                int q = 0, ch;
                char bt[64] = "";
                if (!strchr(lin, '\n')) { // linha longa: descarta o resto
                    while ((ch = fgetc(f)) != '\n' && ch != EOF) {
                    }
                }
                // FORTE e DEUS só como palavra inteira (DEUS_OFF não liga)
                char pal[16] = "";
                sscanf(lin, "%15s", pal);
                if (!strcmp(pal, "FORTE")) {
                    roteiro_forte = 1;
                    continue;
                }
                if (!strcmp(pal, "DEUS")) {
                    g_Ps2Deus = 1;
                    continue;
                }
                if (lin[0] == '#' || sscanf(lin, "%d %63s", &q, bt) < 1) {
                    continue;
                }
                if (q <= 0) {
                    printf("ps2: roteiro: linha ignorada (quadros <= 0): %s", lin);
                    continue;
                }
                if (roteiro_n == ROTEIRO_MAX) {
                    printf("ps2: roteiro: mais de %d passos, o resto ficou de fora\n",
                           ROTEIRO_MAX);
                    break;
                }
                uint16_t b = 0;
                roteiro[roteiro_n].vram = 0;
                for (char* c = bt; *c; c++) {
                    switch (*c) {
                    case 'C': b |= KIT_BOTAO_CIMA; break;
                    case 'B': b |= KIT_BOTAO_BAIXO; break;
                    case 'E': b |= KIT_BOTAO_ESQUERDA; break;
                    case 'D': b |= KIT_BOTAO_DIREITA; break;
                    case 'S': b |= KIT_BOTAO_START; break;
                    case 'X': b |= KIT_BOTAO_X; break;
                    case 'O': b |= KIT_BOTAO_CIRCULO; break;
                    case 'T': b |= KIT_BOTAO_TRIANGULO; break;
                    case 'Q': b |= KIT_BOTAO_QUADRADO; break;
                    case 'Y': b |= KIT_BOTAO_SELECT; break;
                    case 'L': b |= KIT_BOTAO_L3; break;
                    case '-': break;
                    case 'V': roteiro[roteiro_n].vram = 1; break;
                    default:
                        printf("ps2: roteiro: botão '%c' desconhecido\n", *c);
                        break;
                    }
                }
                roteiro[roteiro_n].quadros = (unsigned)q;
                roteiro[roteiro_n].botoes = b;
                roteiro_n++;
            }
            fclose(f);
            printf("ps2: roteiro.txt com %d passo(s)%s%s%s\n", roteiro_n,
                   roteiro_n ? "" : " (vazio: START periódico)",
                   roteiro_forte ? ", FORTE" : "", g_Ps2Deus ? ", DEUS" : "");
        }
    }
    if (!roteiro_n) {
        // sem roteiro: START por 6 quadros a cada 3 s
        return (quadro > 120 && (quadro % 180) < 6) ? KIT_BOTAO_START : 0;
    }
    for (int i = 0; i < roteiro_n; i++) {
        if (quadro < roteiro[i].quadros) {
            if (roteiro[i].vram) { // uma vez só, no 1º quadro em que o passo vale
                roteiro[i].vram = 0;
                char nome[32];
                snprintf(nome, sizeof(nome), "vram_%d.bin", i);
                Ps2Gpu_DespejarVram(nome);
            }
            return roteiro[i].botoes;
        }
        quadro -= roteiro[i].quadros;
    }
    return 0; // fim do roteiro: solta tudo
}
#endif

void Psyz_PadsPoll(void) {
    char frame[PSYZ_PAD_BUF_LEN];
    for (int porta = 0; porta < 2; porta++) {
        kit_controle_estado e;
        kit_controle_ler(porta, &e);
        uint16_t b = e.conectado ? e.botoes : 0xFFFFu; // ativo em 0
#ifdef PS2_AUTO_START
        if (porta == 0) {
            uint16_t r = RoteiroBotoes(g_Ps2QuadrosTotal);
            b &= (uint16_t)~r;
            e.conectado = 1;
            if (roteiro_forte) {
                // offsets do PlayerStatus (game.h) no build do PS2: hp 0x23C,
                // hpMax 0x240, statsBase[STR] 0x254 (só teste; conferidos por
                // STATIC_ASSERT em src/pc/sotn.c)
                extern char g_Status[];
                *(int32_t*)(g_Status + 0x240) = 9999;
                *(int32_t*)(g_Status + 0x23C) = 9999;
                *(int32_t*)(g_Status + 0x254) = 999;
            }
        }
#endif
#ifdef PS2_TRAPACAS
        if (porta == 0) {
            // o menu de trapaças lê daqui; aberto, o jogo não vê os botões
            g_Ps2PadTrapaca = (uint16_t)~b;
            if (g_Ps2PadBloqueado) {
                b = 0xFFFFu;
            } else if (g_Ps2PadTrapaca & KIT_BOTAO_L3) {
                // SELECT com L3 é o atalho do menu: o jogo não vê o SELECT
                // (sozinho ele abre o mapa)
                b |= KIT_BOTAO_SELECT;
            }
        }
#endif
        if (!e.conectado) {
            memset(frame, 0xFF, sizeof(frame)); // porta sem controle
        } else {
            // formato do PsyZ (sdl3_common.h BuildPadFrame): byte 2 =
            // Select..Esquerda, byte 3 = L2..Quadrado, ativos em 0
            memset(frame, 0, sizeof(frame));
            frame[0] = 0x00;
            frame[1] = (char)PSYZ_CTRL_DIGITAL_PAD;
            frame[2] = (char)(b & 0xFF);
            frame[3] = (char)(b >> 8);
        }
        Psyz_PadsSet(porta, frame, sizeof(frame));
    }
}

// ---- diversos ----------------------------------------------------------------
void Psyz_SetTitle(const char* str) { (void)str; }
void Psyz_SetWindowScale(int scale) { (void)scale; }
int Psyz_QuitRequested(void) { return 0; }
int Psyz_DebugServer(int port) {
    (void)port;
    return -1;
}
void Psyz_DebugServerStop(void) {}
void ResetPlatform(void) {} // chamado por ResetGame (src/pc/sotn.c) ao sair
