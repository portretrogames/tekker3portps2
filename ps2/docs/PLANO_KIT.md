# Plano: bibliotecas compartilhadas entre os ports (ps2-port-kit)

Decisão (15/11/2026): **repositório novo** no GitHub (ex.: `ps2-port-kit`),
usado por cada jogo como **submódulo git**. Fazer **depois** de resolver a
lentidão no PS2 real (log do console), para não misturar mudanças.

## Arquitetura (3 camadas; ideias da revisão do ChatGPT incorporadas)
1. **Base PS2** — IOP, USB, arquivos, controle, vídeo, tempo, memória,
   diagnóstico. Serve para qualquer port (inclusive SNES/Mario).
2. **Compatibilidade PS1** (opcional) — GPU/GS, GTE, MDEC, CD, BIOS.
3. **Jogo** — código recompilado, overlays, nomes de arquivos, ajustes.

Regras:
- a biblioteca não conhece Tekken, `TEKKEN3.BIN`, SLUS, caminhos ou offsets
  do jogo; o projeto passa isso por configuração (`jogo.h`);
- preparar o armazenamento é separado de procurar os assets do jogo
  (hoje `iop_usb.c` mistura os dois);
- a biblioteca devolve resultados claros; o programa principal decide como
  reagir a erros;
- manter os dois caminhos: `host:` (PCSX2) e USB (console);
- interfaces pequenas em C, dependências explícitas, nada para recursos
  que ainda não existem;
- headers públicos separados dos internos; documentação de uso, dependências
  e limitações; exemplo mínimo sem assets do Tekken; CHANGELOG; origem e
  licença do código reaproveitado; nada de dump/código recompilado no kit;
- cada extração: compila o ELF, testes existentes + testes do contrato do
  módulo, Tekken usando o módulo, e registro do que foi testado **no host,
  no PCSX2 e no PS2 físico** (PCSX2 não prova o console).

## Situação
- **Etapa 1 FEITA (15/11/2026, kit 0.1.0):** `kit/` com controle,
  armazenamento e diagnóstico; o Tekken usa o kit (`ps2/runtime/jogo.h`
  guarda nomes/versão). Testado: host e PCSX2 (exemplo `kit/exemplo` e
  Tekken com FORCAR_IOP). PS2 físico: pendente.
- **Etapa 3 adiantada + começo da etapa 2 (02/12/2026, kit 0.4.0):** o kit
  virou repositório próprio em `PORT RETROGAMES/PS2/ps2-port-kit` (histórico
  do `kit/` trazido por `git subtree split`). **Uso interno por decisão do
  Guilherme (02/12): não publicar no GitHub nem virar submódulo.** O `kit/` daqui
  é **cópia** feita por `ps2-port-kit/ferramentas/sincronizar.sh` (origem em
  `kit/ORIGEM.txt`); o `check.sh` acusa se a cópia for editada. **Corrigir o
  kit sempre na base** e sincronizar. Camada PS1 começada: `kit/ps1/` com gte,
  mdec, spu, pad, memory, codigo, cartao_ps1, `ram.h`, `io.h` (sem mudança;
  ELF sem depuração **idêntico** ao de antes, `make test` ok). Ficam aqui por
  usarem `quente.h`/`jogo.h`: gpu, gs_render, io.c, cdrom, bios_hle, ram.c,
  interp, video_gs, som. O SOTN usa a mesma base PS2 (não a `ps1/`, licença).
- **Etapa 2 FEITA na forma "mover sem mudar" (02/12/2026, kit 0.5.0):** o
  resto (gpu, gs_render, video_gs, cdrom, som, bios_hle, io, ram, interp,
  stubs, fast_memory.h, janela.h, quente.h, nativo_overlay.h) foi para
  `kit/ps1/`. O que era do Tekken virou `#define` no `ps2/runtime/jogo.h`
  (`JOGO_DISCO_NOMES`, `JOGO_DISCO_RESERVA`, `JOGO_CDDA_NOMES`,
  `JOGO_PC_ESPERA_A/B/C`, `JOGO_PAD_VBLANK`). ELF sem depuração idêntico,
  `make test` e `check.sh` ok. **Ainda não feitas** as correções previstas
  antes da extração (leitura VRAM→CPU pela sombra, render-to-texture 4/8 bits,
  sprites espelhados, custo por polígono): agora se fazem na base. O
  `quente.h` e as posições de pilha foram medidos no Tekken; outro jogo pode
  precisar medir de novo (`PS2_PILHA_*` aceitam `-D`). Próximo: provar a base
  num segundo jogo (Yu-Gi-Oh ou um jogo novo pelo psxrecomp).

## Etapas
- **Etapa 1 (baixo risco):** só três módulos, primeiro numa pasta do
  próprio projeto (`kit/`), depois movidos para o repositório:
  - *controle* — iniciar, leitura digital, estado de conexão, falhas;
    interface para 2 portas (sem prometer analógico/vibração);
  - *armazenamento* — IOP/USB, espera da montagem, abrir arquivos, erros
    claros (a procura do `.bin`/SLUS vai para o jogo);
  - *diagnóstico* — mensagens por subsistema, níveis de log, log em
    arquivo (reabre a cada ~2 s), medição básica de tempo, painel.
- **Etapa 2:** GS/GPU, MDEC, GTE, CD, BIOS → camada PS1. Antes, corrigir as
  falhas conhecidas: leituras VRAM→CPU pela sombra, render-to-texture em
  páginas 4/8 bits, sprites espelhados, custo por polígono.
- **Etapa 3:** repositório `ps2-port-kit` como submódulo do Tekken; avaliar
  o Yu-Gi-Oh.

## 1. Base PS2 (qualquer port: Tekken, Yu-Gi-Oh, Mario)
| módulo | origem neste projeto |
|---|---|
| boot USB/OPL (IOP, iomanX, fileXio, usbd, bdm, FAT32/exFAT) | runtime/iop_usb.* |
| log em arquivo no pendrive (reabre a cada ~2 s) | runtime/main.c (ps2_log_gravar) |
| painel de texto na tela (fonte 3x5) | runtime/gs_render.c (desenhar_painel) |
| controle do PS2 (libpad) | runtime/controle_ps2.* |
| vídeo: gsKit em FIELD 640x448, fila UCAB para o GIF | video_gs.c / gs_render.c |
| teste automático PCSX2 Linux + captura | tools/rodar_pcsx2_linux.sh, docs/PCSX2_LINUX.md |
| `make pacote` (APPS/<JOGO>/ + title.cfg do OPL) | Makefile |
| futuro: memory card, intro/créditos padrão | — |

## 2. Runtime PS1 (Tekken, Yu-Gi-Oh e futuros jogos de PS1)
| módulo | arquivos |
|---|---|
| RAM, memória, código sujo | ram.*, fast_memory.h, memory.c, codigo.c |
| I/O: IRQ, timers, DMA, orçamento da GPU | io.* |
| GPU do PS1: software (reserva) + GS | gpu.*, gs_render.* |
| MDEC (vídeos) | mdec.* |
| GTE | gte.* |
| CD-ROM + executável lido do .bin (SYSTEM.CNF) | cdrom.*, parte do main.c |
| BIOS HLE, exceções, eventos | bios_hle.* |
| controle PS1 (SIO) | pad.* |
| interpretador de overlays | interp.* |
| testes de regressão | tests/ |

- **0.12.0 (03/12/2026, Tekken V62):** o carregador do PS-X EXE foi para `kit/ps1/exe.c`, o que a
  camada PS1 pede ao port está em `kit/ps1/jogo_ganchos.h`, e o Tekken usa as telas comuns do kit
  (abertura, erro sem o disco, trapaças) em `runtime/telas.c` no lugar da `abertura.c` própria.
  `comprimir_elf.sh` e `gerar_icone.py` agora são do kit (`tools/` tem só atalhos).
- **AJUSTES (vídeo 240p/480p, 4:3/16:9, idioma) — plano, não feito:** a tela é fixa em 640 x 448 no
  `kit/ps1/video_gs.c` (gsKit, entrelaçado). Para a tela AJUSTES do kit valer no Tekken: (1) o
  `video_gs.c` aceitar o modo escolhido (240p progressivo e 480p) sem mudar o desenho do GS (a VRAM do PS1
  fica no GS: medir se cabe no 480p); (2) guardar a escolha (o cartão do PS2 já tem a pasta
  `TEKKEN3PS2`); (3) abrir as trapaças pela AJUSTES em vez da lista antes do jogo. Sem 16:9 (o jogo
  desenha em 4:3: `sem_16_9 = 1`). Trapaças no meio do jogo (L2+R2+SELECT) ficam de fora: pausar o
  jogo para a lista mexe nos timers do PS1 imitados.

## 3. O que fica em cada jogo
- código gerado (gerado/), sementes de ponteiros
- `jogo.h`: nome do executável, nomes do .bin, título do OPL, pasta
- ajustes específicos (ex.: ENDX do SPU, se outro jogo precisar diferente)

## Passos (quando for a hora)
1. Criar o repositório e mover os módulos com histórico.
2. Trocar constantes do Tekken por `jogo.h`.
3. Tekken passa a usar o kit como submódulo; testes e PCSX2 iguais.
4. Avaliar o port do Yu-Gi-Oh para usar o kit (ele é PS1, mesma lógica).
