// SPDX-License-Identifier: MIT
// Backend PS2 do PsyZ: desenho (etapa 3).
//
// Dois caminhos:
//  - GS (padrão): cada primitiva vai para o gs_render.c (do port do Tekken 3,
//    testado no console), que desenha na VRAM do PS1 guardada na memória do
//    GS. O estado E1..E6 do PS1 é remontado a partir dos Draw_Set* do PsyZ.
//  - software: o rasterizador do próprio PsyZ (sdl3_software.c, sem SDL)
//    desenha numa VRAM na RAM, mostrada como textura. Correto, mas lento
//    (~6 quadros/s no título, PCSX2 21/11/2026). Usado se o GS não iniciar ou
//    com -DPS2_SOFTWARE (compilar com PS2_SOFTWARE=1): é a imagem de referência.
//
// Nos dois casos a VRAM na RAM ("sombra") recebe uploads, cópias e
// preenchimentos (pelo rasterizador): o gs_render monta as texturas de 4/8
// bits a partir dela e o jogo lê a VRAM de volta (StoreImage) dela, como no
// Tekken. O que o GS desenha não volta para a sombra.
//
// rasterizer.h primeiro: ele inclui o libgpu.h com RECT renomeado para
// PS1_RECT (como o sdl3_software.c), e o draw.h declara Draw_* com PS1_RECT.
#include "platform/rasterizer.h" // psyz/src/platform: software_rasterizer
#include <psyz.h>
#include <psyz/log.h>
#include <psyz/video.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "gs_render.h"
#include "psyz/os.h" // psyz/src/psyz/os.h
#include "kit/diagnostico.h"
#include "psyz_ps2.h"

#define QUADRO_US 16683 // NTSC: 1/59,94 s (relógio, se a tela não iniciar)
#define R software_rasterizer

// Ciclos do EE (registrador COUNT, 294,912 MHz): medir cada primitiva pelo
// relógio do kernel custaria duas chamadas por primitiva (centenas por quadro)
static inline uint32_t Ciclos(void) {
    uint32_t c;
    __asm__ volatile("mfc0 %0, $9" : "=r"(c));
    return c;
}
#define CICLOS_POR_US 295u

static bool iniciado, tela_ok, usa_gs;
static uint32_t vsync_anterior_us, log_anterior_us;
static unsigned int vblank_anterior;
static PsyzVsyncMode vsync_mode = PSYZ_VSYNC_AUTO;
static PsyzDitherMode dither_mode = PSYZ_DITHER_AUTO;
static PsyzAspectMode aspect_mode = PSYZ_ASPECT_DISPLAY;
static PsyzAnchor anchor = PSYZ_ANCHOR_CENTER;

// estado do PS1 no formato dos comandos GP0 E1..E6 (o gs_render usa assim)
static struct {
    uint32_t modo;     // E1 (bits 0-13)
    uint32_t janela;   // E2
    uint32_t area_ini; // E3: x 0-9, y 10-18
    uint32_t area_fim; // E4
    int ox, oy;        // E5 (já com sinal)
    uint32_t mascara;  // E6: bit 0 grava máscara, bit 1 respeita
} gp;

// o que o PS1 mostra
static struct {
    int x, y, w, h;
    bool cor24, ligado;
} disp = {0, 0, 256, 240, false, true};

static struct {
    unsigned quadros, prims, carrega, le;
    uint32_t quadro_max_us, tela_us;
    uint64_t desenho_ciclos;
} conta;
unsigned int g_Ps2QuadrosTotal; // ps2_interno.h

bool InitPlatform(void) {
    if (iniciado) {
        return true;
    }
    iniciado = true;
    SoftwareRasterizer_Reset();
    gp.area_fim = 1023u | (511u << 10);
#ifdef PS2_SOFTWARE
    const int pedir_gs = 0;
#else
    const int pedir_gs = 1;
#endif
    // telas no 480i (toda TV mostra), a tela AJUSTES escolhe o modo do jogo e
    // só então a VRAM do PS1 vai para o GS (a memória do GS muda com o modo)
    tela_ok = Ps2Tela_AbrirModo(PS2_TELA_MENU, 0) == 0;
    if (tela_ok) {
        int larga = 0, modo = Ps2Telas_Ajustes(&larga);
        if (modo != Ps2Tela_Modo()) {
            tela_ok = Ps2Tela_AbrirModo(modo, larga) == 0;
        } else {
            Ps2Tela_Larga(larga); // o modo já está aberto (o "apareceu?"): só a largura (revisão)
        }
    }
    tela_ok = tela_ok && Ps2Tela_IniciarDesenho(SoftwareRasterizer_GetVram(), pedir_gs) == 0;
    usa_gs = tela_ok && pedir_gs && g_gsr_ativo;
    vblank_anterior = Ps2Tela_VBlanks();
    vsync_anterior_us = log_anterior_us = Psyz_OsNowUs();
    INFOF("ps2: desenho %s, tela %s", usa_gs ? "no GS (gs_render)" : "por software",
          tela_ok ? "no GS" : "FALHOU (sem imagem)");
    if (tela_ok) {
        Ps2Telas_Abertura(); // kit 0.11: vinheta da Retrogames antes do jogo
        vblank_anterior = Ps2Tela_VBlanks();
        vsync_anterior_us = log_anterior_us = Psyz_OsNowUs();
        // a abertura não é um quadro do jogo: o log começa do zero depois dela
        memset(&conta, 0, sizeof(conta));
    }
    return true;
}

void Ps2Gpu_IniciarTela(void) { InitPlatform(); } // ps2_interno.h (tela de erro)

// ---- estado ------------------------------------------------------------------
void Draw_Reset(void) {
    R.reset();
    memset(&gp, 0, sizeof(gp));
    gp.area_fim = 1023u | (511u << 10);
}
void Draw_SetTexpageMode(ParamDrawTexpageMode* p) {
    R.texpage_mode(p);
    gp.modo = *(u16*)p & 0x3fffu; // mesmo campo que o sdl3_software.c lê
}
void Draw_SetTextureWindow(unsigned int mx, unsigned int my, unsigned int ox,
                           unsigned int oy) {
    R.texture_window(mx, my, ox, oy);
    gp.janela = (mx & 31u) | ((my & 31u) << 5) | ((ox & 31u) << 10) | ((oy & 31u) << 15);
}
void Draw_SetAreaStart(int x, int y) {
    R.area_start(x, y);
    gp.area_ini = ((unsigned)x & 1023u) | (((unsigned)y & 511u) << 10);
}
void Draw_SetAreaEnd(int x, int y) {
    R.area_end(x, y);
    gp.area_fim = ((unsigned)x & 1023u) | (((unsigned)y & 511u) << 10);
}
void Draw_SetOffset(int x, int y) {
    R.offset(x, y);
    gp.ox = x;
    gp.oy = y;
}
int Draw_SetHorizontalGrid(unsigned int s, unsigned int t) {
    return R.horizontal_grid(s, t);
}
void Draw_SetMask(int a, int b) {
    R.mask(a, b);
    gp.mascara = (a ? 1u : 0u) | (b ? 2u : 0u);
}

static GsrEstado Estado(void) {
    GsrEstado e;
    e.modo = gp.modo;
    e.janela = gp.janela;
    e.area_ini = gp.area_ini;
    e.area_fim = gp.area_fim;
    e.mascara = gp.mascara;
    return e;
}

// ---- transferências (sombra sempre; GS também) --------------------------------
static int Recortar(int* x, int* y, int* w, int* h);

void Draw_ClearImage(PS1_RECT* r, u_char cr, u_char cg, u_char cb) {
    // Retângulo EXATO, como o rasterizador do PsyZ e a versão PC. Não usar a
    // regra do comando de preenchimento da GPU (x múltiplo de 16, largura
    // arredondada para 16, como no Tekken): o SOTN limpa faixas de 1 coluna
    // ao lado de cada quadro do personagem logo depois de enviá-lo, e o
    // arredondamento apagava o próprio Richter/Alucard (teste no console de
    // 21/11/2026: o personagem não aparecia).
    int x = r->x, y = r->y, w = r->w, h = r->h;
    if (!Recortar(&x, &y, &w, &h)) {
        return;
    }
    PS1_RECT a = {(short)x, (short)y, (short)w, (short)h};
    R.clear_image(&a, cr, cg, cb);
    if (usa_gs) {
        uint16_t c = (uint16_t)((cr >> 3) | ((cg >> 3) << 5) | ((cb >> 3) << 10));
        gsr_preencher((unsigned)x, (unsigned)y, (unsigned)w, (unsigned)h, c);
    }
}
// Recorta o retângulo na VRAM (1024x512) como o rasterizador faz na sombra,
// para a sombra e o GS receberem exatamente a mesma área. 0 = nada sobrou.
static int Recortar(int* x, int* y, int* w, int* h) {
    if (*x < 0) { *w += *x; *x = 0; }
    if (*y < 0) { *h += *y; *y = 0; }
    if (*x + *w > 1024) { *w = 1024 - *x; }
    if (*y + *h > 512) { *h = 512 - *y; }
    return *w > 0 && *h > 0;
}

// LoadImage com a tela em 24 bits (vídeo) não vai ao GS (ver abaixo); o que
// ficou só na sombra vai ao GS quando a tela volta a 16 bits
static int sujo, sujo_x0, sujo_y0, sujo_x1, sujo_y1;

void Draw_LoadImage(PS1_RECT* r, u_long* p) {
    conta.carrega++;
    R.load_image(r, p);
    int x = r->x, y = r->y, w = r->w, h = r->h;
    // fonte 8x8 do F_GAME.BIN: letras acentuadas da tradução (ps2_fonte_pt.c)
    if (Ps2FontePt_EhAFonte(x, y, w, h)) {
        static int avisou;
        int ok = Ps2FontePt_Aplicar((uint16_t*)SoftwareRasterizer_GetVram());
        if (!avisou) {
            avisou = 1;
            INFOF("fonte 8x8: acentos %s", ok ? "aplicados" : "NAO (fonte diferente)");
        }
    }
    // imagens com texto da tradução (ps2_imagens_pt.c): a área trocada pode
    // estar fora do retângulo desta carga (completou uma imagem que veio em
    // fatias), então o que vai ao GS passa a ser a união dos dois
    {
        int ix, iy, iw, ih;
        int n = Ps2ImagensPt_Aplicar((uint16_t*)SoftwareRasterizer_GetVram(), x, y,
                                     w, h, &ix, &iy, &iw, &ih);
        if (n) {
            int x1 = x + w > ix + iw ? x + w : ix + iw;
            int y1 = y + h > iy + ih ? y + h : iy + ih;
            x = x < ix ? x : ix;
            y = y < iy ? y : iy;
            w = x1 - x;
            h = y1 - y;
            INFOF("imagens pt: %d trocada(s) em %d,%d %dx%d", n, ix, iy, iw, ih);
        }
    }
    // tela em 24 bits (vídeo): os quadros só são lidos da sombra (Mostrar);
    // mandar cada fatia também ao GS custava ~8 ms por quadro no console
    if (usa_gs && Recortar(&x, &y, &w, &h)) {
        if (!disp.cor24) {
            gsr_enviar(SoftwareRasterizer_GetVram(), (unsigned)x, (unsigned)y,
                       (unsigned)w, (unsigned)h);
        } else if (!sujo) {
            sujo = 1;
            sujo_x0 = x, sujo_y0 = y, sujo_x1 = x + w, sujo_y1 = y + h;
        } else {
            sujo_x0 = x < sujo_x0 ? x : sujo_x0;
            sujo_y0 = y < sujo_y0 ? y : sujo_y0;
            sujo_x1 = x + w > sujo_x1 ? x + w : sujo_x1;
            sujo_y1 = y + h > sujo_y1 ? y + h : sujo_y1;
        }
    }
}
#ifdef PS2_AUTO_START
void Ps2Gpu_DespejarVram(const char* nome) {
    FILE* f = fopen(nome, "wb");
    if (!f) {
        INFOF("vram: não abriu %s", nome);
        return;
    }
    size_t n = fwrite(SoftwareRasterizer_GetVram(), 2, 1024 * 512, f);
    fclose(f);
    INFOF("vram: %s (%u pontos)", nome, (unsigned)n);
}
#endif
void Draw_StoreImage(PS1_RECT* r, u_long* p) {
    // Lê da sombra: o que o GS desenhou NÃO volta (como no Tekken). Se algum
    // dia aparecer imagem errada depois de um StoreImage, o log diz que área
    // o jogo leu (ver o catálogo de erros).
    static unsigned vezes;
    if (usa_gs && vezes < 40) {
        vezes++;
        INFOF("StoreImage %d,%d %dx%d (lido da sombra, não do GS)", r->x, r->y,
              r->w, r->h);
    }
    conta.le++;
    R.store_image(r, p);
}
void Draw_MoveImage(PS1_RECT* r, unsigned int dx, unsigned int dy) {
    // Na sombra, cópia própria: o rasterizador do PsyZ copia linha a linha de
    // cima para baixo e estraga a origem quando o destino fica abaixo dela.
    // O PsyZ passa o destino (short) como unsigned: volta para int com sinal.
    int sx = r->x, sy = r->y, w = r->w, h = r->h;
    int x = (int)(short)dx, y = (int)(short)dy;
    // recorta origem e destino juntos: o que sai de um lado sai do outro
    if (sx < 0) { x -= sx; w += sx; sx = 0; }
    if (sy < 0) { y -= sy; h += sy; sy = 0; }
    if (x < 0) { sx -= x; w += x; x = 0; }
    if (y < 0) { sy -= y; h += y; y = 0; }
    if (sx + w > 1024) { w = 1024 - sx; }
    if (sy + h > 512) { h = 512 - sy; }
    if (x + w > 1024) { w = 1024 - x; }
    if (y + h > 512) { h = 512 - y; }
    if (w <= 0 || h <= 0) {
        return;
    }
    u16* v = (u16*)SoftwareRasterizer_GetVram();
    int de_baixo = y > sy; // destino abaixo: começa pela última linha
    for (int k = 0; k < h; k++) {
        int j = de_baixo ? h - 1 - k : k;
        memmove(&v[(y + j) * 1024 + x], &v[(sy + j) * 1024 + sx], (size_t)w * 2);
    }
    if (usa_gs) {
        gsr_copiar((unsigned)sx, (unsigned)sy, (unsigned)x, (unsigned)y,
                   (unsigned)w, (unsigned)h);
    }
}
void Draw_ResetBuffer(void) { R.reset_buffer(); }
void Draw_FlushBuffer(void) {
    R.flush_buffer();
    if (usa_gs) {
        gsr_flush();
    }
}
int Draw_ExequeSync(void) { return R.exeque_sync(); }

// ---- primitivas no GS --------------------------------------------------------
static inline int S11(uint32_t n) { return (int)((int32_t)(n << 21) >> 21); }

static GsrVertice Vertice(uint32_t pos, uint32_t cor, uint32_t uv) {
    GsrVertice v;
    v.x = S11(pos) + gp.ox;
    v.y = S11(pos >> 16) + gp.oy;
    v.u = (int)(uv & 255u);
    v.v = (int)((uv >> 8) & 255u);
    v.r = (int)(cor & 255u);
    v.g = (int)((cor >> 8) & 255u);
    v.b = (int)((cor >> 16) & 255u);
    return v;
}

// Mesmo tamanho de pacote que o sdl3_software.c/PSP devolvem
static int PrimGs(const uint32_t* pk, int max_len) {
    uint32_t op = pk[0] >> 24;
    if (op >= 0x20 && op <= 0x3f) { // polígono
        int n = (op & 8u) ? 4 : 3, tex = (op & 4u) ? 1 : 0, gour = (op & 16u) ? 1 : 0;
        int tam = 1 + n * (1 + tex) + (n - 1) * gour;
        if (max_len < tam) {
            return max_len;
        }
        uint32_t clut = 0;
        if (tex) {
            clut = pk[2] >> 16;
            // a página de textura vem no 2º vértice (como no Tekken/PS1)
            gp.modo = (gp.modo & ~0x9ffu) | ((pk[gour ? 5 : 4] >> 16) & 0x9ffu);
        }
        GsrEstado e = Estado();
        gsr_poligono_pk(&e, pk, op, clut, gp.ox, gp.oy);
        return tam;
    }
    if (op >= 0x60 && op <= 0x7f) { // retângulo
        int tex = (op & 4u) ? 1 : 0, var = ((op >> 3) & 3u) == 0;
        int tam = 2 + tex + var;
        if (max_len < tam) {
            return max_len;
        }
        uint32_t uv = tex ? pk[2] : 0, clut = uv >> 16;
        int w, h;
        switch ((op >> 3) & 3u) {
        case 0:
            w = (int)(pk[2 + tex] & 1023u);
            h = (int)((pk[2 + tex] >> 16) & 511u);
            break;
        case 1: w = h = 1; break;
        case 2: w = h = 8; break;
        default: w = h = 16; break;
        }
        GsrVertice a = Vertice(pk[1], pk[0], uv);
        GsrEstado e = Estado();
        gsr_sprite(&e, &a, w, h, op, clut);
        return tam;
    }
    if (op >= 0x40 && op <= 0x5f) { // linha / polilinha
        int gour = (op & 16u) ? 1 : 0, poli = (op & 8u) ? 1 : 0;
        int passo = gour ? 2 : 1;
        // [cor] xy0 ([cor] xy1)... ; polilinha termina em 0x5xxx5xxx
        int i = 1;
        uint32_t cor = pk[0];
        if (i >= max_len) {
            return max_len;
        }
        GsrVertice a = Vertice(pk[i++], cor, 0);
        GsrEstado e = Estado();
        int seg = 0;
        while (i < max_len) {
            if (poli && seg >= 1 && (pk[i] & 0xF000F000u) == 0x50005000u) {
                i++; // terminadora (1 palavra só)
                break;
            }
            if (i + passo > max_len) {
                i = max_len; // pacote cortado
                break;
            }
            uint32_t c2 = gour ? pk[i++] : pk[0];
            GsrVertice b = Vertice(pk[i++], c2, 0);
            gsr_linha(&e, &a, &b, op);
            a = b;
            seg++;
            if (!poli) {
                break;
            }
        }
        return i < max_len ? i : max_len;
    }
    LOG_ONCE("comando GP0 %02X fora do esperado", (unsigned)op);
    return 1;
}

int Draw_PushPrim(u_long* packets, int max_len) {
    if (!iniciado) {
        InitPlatform();
    }
    uint32_t t0 = Ciclos();
    int n = usa_gs ? PrimGs((const uint32_t*)packets, max_len)
                   : R.push_prim(packets, max_len);
    conta.desenho_ciclos += Ciclos() - t0;
    conta.prims++;
    return n;
}

// ---- área mostrada -----------------------------------------------------------
void Draw_DisplayEnable(unsigned int on) { disp.ligado = on != 0; }
void Draw_DisplayArea(unsigned int x, unsigned int y) {
    disp.x = (int)(x & 1023u);
    disp.y = (int)(y & 511u);
}
void Draw_DisplayHorizontalRange(unsigned int a, unsigned int b) { (void)a; (void)b; }
void Draw_DisplayVerticalRange(unsigned int a, unsigned int b) { (void)a; (void)b; }
void Draw_SetDisplayMode(DisplayMode* m) {
    static const int larguras[4] = {256, 320, 512, 640};
    disp.w = m->horizontal_resolution_384 ? 384 : larguras[m->horizontal_resolution];
    disp.h = m->vertical_resolution ? 480 : 240;
    int antes = disp.cor24;
    disp.cor24 = m->rgb24 != 0;
    if (antes && !disp.cor24 && sujo && usa_gs) { // fim do vídeo
        gsr_enviar(SoftwareRasterizer_GetVram(), (unsigned)sujo_x0, (unsigned)sujo_y0,
                   (unsigned)(sujo_x1 - sujo_x0), (unsigned)(sujo_y1 - sujo_y0));
        sujo = 0;
    }
}
void Draw_PutDispEnv(DISPENV* d) { (void)d; } // chega por DisplayArea/Mode

// ---- VSync -----------------------------------------------------------------
static void LogQuadro(uint32_t agora) {
    if (agora - log_anterior_us < 2000000) {
        return;
    }
    uint32_t dt = agora - log_anterior_us;
    unsigned q = conta.quadros ? conta.quadros : 1;
    Ps2SomEst som;
    Ps2Som_Estatisticas(&som);
    // ps2_xa.c: setores de XA lidos e faltas (totais; aqui a diferença)
    static unsigned xa_antes, falta_antes;
    unsigned xa_agora, falta_agora;
    Ps2Xa_Estatisticas(&xa_agora, &falta_agora);
    unsigned xa_lidos = xa_agora - xa_antes, xa_faltas = falta_agora - falta_antes;
    xa_antes = xa_agora;
    falta_antes = falta_agora;
    INFOF("quadro: total=%u em2s=%u (%u.%u/s) max=%uus desenho=%uus/q tela=%uus/q "
          "prims=%u/q carrega=%u le=%u disp=%d,%d %dx%d%s som=%uus/vb (spu %u) vb=%u fila=%u aj=%d desc=%u sil=%u voo=%u est=%u%% xa=%u xafalta=%u",
          g_Ps2QuadrosTotal, conta.quadros,
          (unsigned)((conta.quadros * 1000000ull) / dt),
          (unsigned)(((conta.quadros * 10000000ull) / dt) % 10),
          (unsigned)conta.quadro_max_us,
          (unsigned)(conta.desenho_ciclos / CICLOS_POR_US / q),
          (unsigned)(conta.tela_us / q), conta.prims / q, conta.carrega, conta.le,
          disp.x, disp.y, disp.w, disp.h, disp.cor24 ? " 24b" : "",
          som.acordou ? som.us / som.acordou : 0,
          som.acordou ? som.spu_us / som.acordou : 0, som.acordou, som.fila, som.ajuste,
          som.descartado, som.silencio, som.ocupado,
          som.quadros ? som.dif * 100u / som.quadros : 0, xa_lidos, xa_faltas);
    if (som.spu2) { // ps2_spu2.c: o que foi ao IOP nestes ~2 s
        // SPUCNT (bit 7 = eco ligado), EON (vozes no eco) e mBASE do jogo
        unsigned short Psyz_SpuRead(unsigned int reg_offset);
        INFOF("spu2: pacotes=%u regs=%u kb=%u fila=%u ressinc=%u spucnt=%04x eon=%02x%04x "
              "mbase=%04x",
              som.spu2_pacotes, som.spu2_regs, som.spu2_bytes / 1024u, som.spu2_fila,
              som.spu2_ressinc, Psyz_SpuRead(0x1AA), Psyz_SpuRead(0x19A), Psyz_SpuRead(0x198),
              Psyz_SpuRead(0x1A2));
    }
    memset(&conta, 0, sizeof(conta));
    log_anterior_us = agora;
#ifdef PS2_LOG
    // grava no pendrive a cada 30 linhas (~60 s), na troca de fase ou com o
    // buffer pela metade: cada gravação trava de ~50 ms a ~0,6 s no console
    // (abre/escreve/fecha no FAT; a cada 10 s eram as travadinhas do log da
    // V77). Nas primeiras 15 linhas (~30 s) grava toda linha: um travamento no
    // começo deixa rastro (tela preta da V30/V31). Travamento no meio do jogo
    // fica com a vigia (ps2_vigia.c), que grava quando os quadros param.
    extern int g_StageId;
    static unsigned linhas, total;
    static int fase = -1;
    total++;
    if (++linhas >= 30 || total <= 15 || g_StageId != fase ||
        kit_log_pendente() > kit_log_capacidade() / 2) {
        linhas = 0;
        fase = g_StageId;
        kit_log_gravar();
    }
#endif
}

// ps2_vigia.c (sotn_log.elf): o que a tela está mostrando
static unsigned mostrou_preto, mostrou_gs, mostrou_sw;
void Ps2Gpu_Tela(char* s, size_t n) {
    // soma da sombra por quadrante de 256x256 (as texturas do título ficam
    // em x 512-1023): zero = a imagem ainda não chegou à VRAM
    const u16* v = (const u16*)SoftwareRasterizer_GetVram();
    unsigned soma[8] = {0};
    for (int q = 0; q < 8; q++) {
        int x0 = (q & 3) * 256, y0 = (q >> 2) * 256;
        for (int y = y0; y < y0 + 256; y += 8) { // 1 em 64 pixels: barato
            for (int x = x0; x < x0 + 256; x += 8) {
                soma[q] += v[y * 1024 + x];
            }
        }
    }
    snprintf(s, n, "lig=%d d=%d,%d gs=%d g/s/p=%u/%u/%u vram=%x %x %x %x / %x %x %x %x",
             disp.ligado, disp.x, disp.y, usa_gs, mostrou_gs, mostrou_sw, mostrou_preto,
             soma[0], soma[1], soma[2], soma[3], soma[4], soma[5], soma[6], soma[7]);
}

static void Mostrar(void) {
    uint32_t t0 = Psyz_OsNowUs();
    if (!tela_ok) {
        return;
    }
    if (!disp.ligado) {
        mostrou_preto++;
    } else if (usa_gs && !disp.cor24) {
        mostrou_gs++;
    } else {
        mostrou_sw++;
    }
    if (!disp.ligado) {
        Ps2Tela_Mostrar(NULL, 0, 0, 0, 0, 0); // tela preta
    } else if (usa_gs && !disp.cor24) {
        Ps2Tela_MostrarGs(disp.x, disp.y, disp.w, disp.h); // direto da VRAM no GS
    } else {
        // software, ou 24 bits (vídeos: os quadros chegam por LoadImage na sombra)
        Ps2Tela_Mostrar(SoftwareRasterizer_GetVram(), disp.x, disp.y, disp.w,
                        disp.h, disp.cor24);
    }
    conta.tela_us += Psyz_OsNowUs() - t0;
}

int Psyz_VideoVSync(int mode) {
    if (!iniciado) {
        InitPlatform();
    }
    uint32_t agora = Psyz_OsNowUs();
    if (mode < 0) {
        return (int)(tela_ok ? Ps2Tela_VBlanks() : g_Ps2QuadrosTotal);
    }
    int linhas = (int)(((agora - vsync_anterior_us) >> 6) & 0xFFFF); // ~64 us/linha
    if (mode == 1) {
        return linhas;
    }
    int n = mode > 1 ? mode : 1;
    uint32_t gasto = agora - vsync_anterior_us;
    if (gasto > conta.quadro_max_us) {
        conta.quadro_max_us = gasto;
    }
    if (usa_gs) {
        gsr_flush(); // o GS desenha o quadro enquanto o EE espera o VBlank
    }
    if (vsync_mode != PSYZ_VSYNC_LIMITLESS) {
        if (tela_ok) {
            // VBlank de verdade: até n VBlanks desde o VSync anterior; se já
            // passou (quadro atrasado), não espera
            unsigned alvo = vblank_anterior + (unsigned)n;
            while ((int)(Ps2Tela_VBlanks() - alvo) < 0) {
            }
            vblank_anterior = Ps2Tela_VBlanks();
        } else {
            uint32_t alvo = vsync_anterior_us + (uint32_t)n * QUADRO_US;
            while ((int32_t)(Psyz_OsNowUs() - alvo) < 0) {
            }
        }
    }
    // Mostra logo depois do VBlank: há um buffer só na tela, e copiar no meio
    // da varredura da TV rasgaria a imagem. No GS a cópia é de memória do GS
    // para memória do GS e cabe folgada no VBlank.
    Mostrar();
    Ps2Trapacas_Quadro(); // GameShark do kit: L2+R2+SELECT abre a lista; aplica as ligadas
    Ps2Cartao_Quadro(); // gravação do memory card, uma etapa por quadro
    vsync_anterior_us = Psyz_OsNowUs();
    conta.quadros++;
    g_Ps2QuadrosTotal++;
    LogQuadro(vsync_anterior_us);
    return linhas;
}

int Psyz_VideoSetVsyncMode(PsyzVsyncMode m) { vsync_mode = m; return 0; }
PsyzVsyncMode Psyz_VideoGetVsyncMode(void) { return vsync_mode; }
int Psyz_VideoSetDitheringMode(PsyzDitherMode m) { dither_mode = m; return 0; }
PsyzDitherMode Psyz_VideoGetDitheringMode(void) { return dither_mode; }
int Psyz_VideoSetAspectMode(PsyzAspectMode m) { aspect_mode = m; return 0; }
PsyzAspectMode Psyz_VideoGetAspectMode(void) { return aspect_mode; }
PsyzSize Psyz_VideoGetDisplaySize(void) { return (PsyzSize){640, 448}; }
int Psyz_VideoSimulateDisplay(PsyzSize s) { return (s.w == 0 && s.h == 0) ? 0 : -1; }
int Psyz_VideoSetResolution(PsyzSize s) { (void)s; return -1; }
int Psyz_VideoSetAnchor(PsyzAnchor a) { anchor = a; return 0; }
PsyzAnchor Psyz_VideoGetAnchor(void) { return anchor; }
PsyzRect Psyz_VideoGetDrawArea(void) { return (PsyzRect){0, 0, 640, 448}; }
int Psyz_VideoSetInternalResolution(unsigned m) { return m <= 1 ? 0 : -1; }
unsigned Psyz_VideoGetInternalResolution(void) { return 1; }

int Psyz_VideoStats(PsyzVideoStats* s) {
    if (!s) {
        return -1;
    }
    memset(s, 0, sizeof(*s));
    s->target_frame_time_us = QUADRO_US;
    s->total_frames = g_Ps2QuadrosTotal;
    s->using_driver_vsync = tela_ok;
    return 0;
}

unsigned char* Psyz_VideoAllocCapturedFrame(int* w, int* h) {
    (void)w; (void)h;
    return NULL;
}
unsigned char* Psyz_VideoAllocVramDump(int* w, int* h) {
    (void)w; (void)h;
    return NULL;
}
