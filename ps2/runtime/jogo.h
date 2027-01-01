/*
 * jogo.h — tudo o que é específico do Tekken 3 e que as bibliotecas do kit
 * (../kit) NÃO sabem: nomes de arquivos, pastas e a versão mostrada.
 * V62: cada nome aparece uma vez só aqui; o resto do port usa as macros.
 */
#ifndef JOGO_H
#define JOGO_H

#define JOGO_VERSAO_NUM  "V65"
#define JOGO_TITULO      "TEKKEN 3"               /* telas do kit (carregando, erro, trapaças) */

/* ---- nomes de arquivo ---- */
#define JOGO_EXE         "SLUS_004.02"            /* o executável (PS-X EXE); se não estiver solto, sai do disco */
#define JOGO_BIN         "TEKKEN3.BIN"            /* a faixa de dados com o nome curto (o que a tela de erro pede) */
#define JOGO_BIN_REDUMP  "Tekken 3 (USA) (Track 1).bin"   /* o mesmo com o nome do Redump */
#define JOGO_CDDA_REDUMP "Tekken 3 (USA) (Track 2).bin"   /* faixa de áudio */

/* ---- pastas ---- */
#define JOGO_PASTA       "TEKKEN3"                /* APPS/<pasta> do pendrive (OPL) */
#define JOGO_PASTA_USB   "mass:APPS/" JOGO_PASTA "/"   /* reserva quando o ELF está em outro lugar (V53) */
#define JOGO_PASTA_ANTIGA "mass:/" JOGO_PASTA "/"      /* último recurso: a pasta das primeiras versões */
#define JOGO_MC_PASTA    "TEKKEN3PS2"             /* memory card do PS2 (cartao_ps2.c) */
#define JOGO_MC_IMAGEM   "TEKKEN3.MCR"            /* a imagem do cartão do PS1 dentro dela */

/* tratador de VBlank da libpad do jogo (conversa com os controles): io.c
 * adianta as esperas dele (ps2_timer_pad_adianta) */
#define JOGO_PAD_VBLANK  0x80092D34u
/* arquivos que indicam que o pendrive montou (procurados ao lado do ELF) */
#define JOGO_ARQUIVOS    JOGO_BIN, JOGO_BIN_REDUMP, JOGO_EXE

/* ---- Configuração da camada PS1 do kit (kit/ps1, 0.5.0) ---- */
/* cdrom.c: nomes do disco (faixa de dados) procurados na pasta do ELF, na ordem */
#define JOGO_DISCO_NOMES JOGO_BIN, JOGO_BIN_REDUMP, "../" JOGO_BIN_REDUMP
/* cdrom.c: último recurso se nada abriu (caminho do disco e a pasta dele) */
#define JOGO_DISCO_RESERVA        JOGO_PASTA_ANTIGA JOGO_BIN
#define JOGO_DISCO_RESERVA_PASTA  JOGO_PASTA_ANTIGA
/* som.c: faixa de áudio CD-DA (opcional; sem a macro o jogo não tem CD-DA) */
#define JOGO_CDDA_NOMES  JOGO_CDDA_REDUMP, "../" JOGO_CDDA_REDUMP, "TEKKEN3_2.BIN"
/* bios_hle.c (V47): laço de espera do quadro do jogo — IRQ conferida com o PC
 * num destes = jogo parado esperando (tempo livre). Opcional. */
#define JOGO_PC_ESPERA_A 0x80029720u   /* volta do laço */
#define JOGO_PC_ESPERA_B 0x80029728u   /* retorno de 8004CE54 */
#define JOGO_PC_ESPERA_C 0x8004CE54u   /* entrada de 8004CE54 (chamada pelo laço: $ra = B) */

#endif
