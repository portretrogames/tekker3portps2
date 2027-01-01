# psyz/ — backend PS2 da PsyZ (0.34.0)

Para ports feitos a partir de uma **decompilação** (C do jogo) com a
[PsyZ](https://github.com/Xeeynamo/psyz) no lugar da Psy-Q da Sony: a PsyZ
reimplementa a API do PS1 (libgpu, libgte, libcd, libspu, libetc…) e chama um
*backend* para desenhar, tocar som e ler arquivos. Esta pasta é o backend do
PS2. Veio do port do SOTN (`ps2/psyz_ps2/`, onde o jogo inteiro roda a 60
quadros por segundo no console) sem mudar o comportamento: o ELF do SOTN
compilado daqui tem as mesmas funções, do mesmo tamanho, de antes (19/12/2026).

É o outro modelo de port de PS1, ao lado do `ps1/` (recompilação + hardware do
PS1 imitado pelos registradores, Tekken 3 e Crash). Comparação e o que falta na
PsyZ para outros jogos: `_ESTUDO/estudos/guia-hal-psyq-ps2-2026-12-19.md` e
`_ESTUDO/estudos/criacoes/ps1_hal/`.

**Licença: MIT** (cada arquivo diz no SPDX). Serve para port AGPL como o SOTN.
O núcleo da PsyZ, que não está aqui, é MPL-2.0. Nada da Sony.

| arquivo | o que faz | contrato da PsyZ |
|---|---|---|
| `ps2_gpu.c` | desenho: os `Draw_*` da PsyZ montam o estado da GPU do PS1 e mandam as primitivas ao `gs_render`; VSync; caminho por software (`PS2_SOFTWARE`) como referência | `src/draw.h`, `psyz/video.h` |
| `gs_render.c/.h` | GPU do PS1 no GS: VRAM do PS1 na memória do GS (`PSMCT16`), texturas de 4/8 bits por cache `PSMT4/PSMT8` + CLUT lida da VRAM (`CSM2`), semitransparência (`ALPHA`/`PABE`/`TEXA`), dithering (`DTHE`/`DIMX`), máscara, corte | — |
| `ps2_tela.c` | tela (gsKit/dmaKit), modos 240p/480p/480i, 16:9 com faixas, VBlank de verdade | — |
| `ps2_os.c` | relógio, travas, "sinos" e threads do EE (único com o `<kernel.h>` do ps2sdk) | `src/psyz/os.h` |
| `ps2_som.c` | thread de som a cada VBlank: XA/CD-DA em PCM pelo audsrv do kit (`kit/som.h`), reamostrado para 48 kHz | `psyz/audio.h` |
| `ps2_spu2.c` | vozes da SPU do PS1 no chip SPU2 (`kit/som_spu1.h`), com reverberação | ganchos da SPU (patch da PsyZ) |
| `ps2_xa.c` | leitor da música XA (e dos setores dos filmes) adiantado numa thread | libcd (patch) |
| `ps2_filme.c` | filmes `.STR`: setores no anel do `StGetNext` no ritmo do CD | libcd (patch) |
| `ps2_iso.c` | arquivos do jogo lidos de dentro do `.bin` do jogador (ISO9660, `funopen`) | — |
| `ps2_modulos.c/.h` | overlays ligados no ELF; reabrir relê o `.data` e zera o `.bss` | `psyz/module.h` |
| `ps2_resto.c` | controle (`Psyz_PadsPoll`, `kit/controle.h`), log (`psyz_log`), roteiro de teste (AUTO_START) | `psyz/input.h`, `psyz/log.h` |
| `cartao_ps1.c/.h` | memory card do PS1 imitado na RAM (imagem `.mcr` de 128 KB) | — |
| `psyz_ps2.h` | as funções e globais desta camada, para os arquivos do port | — |

Também usa do kit: `src/som.c`, `src/controle.c`, `src/diagnostico.c`, o
audsrv de `iop/audsrv` (com o caminho da SPU do PS1).

## O que o jogo fornece

Um **`jogo_psyz.h`** no include path (o `psyz_ps2.h` inclui no fim) com, pelo
menos, as funções que esta camada chama:

| gancho | quem chama | no SOTN |
|---|---|---|
| `Ps2Telas_Ajustes`, `Ps2Telas_Abertura` | `ps2_gpu.c` (InitPlatform): tela AJUSTES e abertura do kit | `ps2_telas.c` |
| `Ps2Trapacas_Quadro`, `Ps2Cartao_Quadro` | `ps2_gpu.c`, a cada VSync | `ps2_trapacas.c`, `ps2_cartao.c` |
| `Ps2FontePt_EhAFonte/Aplicar`, `Ps2ImagensPt_Aplicar` | `ps2_gpu.c`, depois de `LoadImage` (tradução) | `ps2_fonte_pt.c`, `ps2_imagens_pt.c` |
| `Ps2_CaminhoCd`, `Ps2_LogAgora` | `ps2_iso.c`, `ps2_som.c` | `ps2_main.c` |
| `g_Ps2Passo`, `g_Ps2PassoSom`, `g_Ps2PassoXa`, `g_Ps2SomVoltas`, `g_Ps2VigiaThread` | vários (onde cada thread está, para o vigia do ELF de log) | `ps2_vigia.c` |
| `g_Ps2Deus` (só com `PS2_AUTO_START`/`PS2_TRAPACAS`) | `ps2_resto.c` | patch do jogo |

Um jogo que não tenha tradução, trapaças ou vigia fornece funções vazias e as
globais. Exemplo completo: `Castlevania .../Codigo/ps2/psyz_ps2/jogo_psyz.h`.

## Como usar (CMake do port, como no SOTN)

Os arquivos entram na lista de fontes da PsyZ (`PSYZ_SOURCES`) e no alvo com os
headers do ps2sdk (no SOTN, `psyz_ps2_os`), com `kit/psyz` e a pasta do
`jogo_psyz.h` nos includes. O SOTN faz isso em `ps2/patches/psyz.patch`:

```cmake
list(APPEND PSYZ_SOURCES ${PSYZ_PS2_DIR}/../kit/psyz/ps2_gpu.c ...)
list(APPEND PSYZ_INC ... ${PSYZ_PS2_DIR}/psyz_ps2 ${PSYZ_PS2_DIR}/../kit/psyz)
target_compile_options(psyz_ps2_os BEFORE PRIVATE ... "-I${PS2_KIT}/psyz" "-I${PSYZ_PS2_DIR}/psyz_ps2")
```

`ps2_os.c` e `ps2_tela.c` incluem o `<kernel.h>` do ps2sdk, que tem o mesmo
nome do `<kernel.h>` do PS1 na PsyZ: ficam no alvo à parte, com o ps2sdk antes.

## Ainda é do SOTN em parte

A camada saiu do SOTN como estava; algumas escolhas ainda são dele e viram
opção quando o 2º jogo chegar: os caminhos `disks/us/...` que o `ps2_iso.c`
procura, o roteiro de teste do `ps2_resto.c` (AUTO_START), o nome
`sotn_vigia`/`sotn_log` nos comentários. `gs_render.c` e `cartao_ps1.c` também
existem, em outra versão, na camada `ps1/` (PolyForm NC); estas são as do SOTN.
