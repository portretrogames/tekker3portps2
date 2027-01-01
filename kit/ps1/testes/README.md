# ps1/testes — o kit/ps1 conferido contra um PS1 de verdade (0.18.0, 04/12/2026)

Ferramentas de PC, só de teste: nada daqui entra num ELF. A referência são resultados que o **ps1-tests**
(github.com/JaCzekanski/ps1-tests, MIT) gravou num **console**: o log do GTE, os bytes do MDEC e as fotos da VRAM.
Tudo roda em `$PS1_TESTES` (padrão `~/PROJETOS/_TESTES/ps1-testes`), fora dos repositórios. Relatório que deu
origem: `Playstation 2/_ESTUDO/estudos/teste-ps1-tests-2026-12-04.md`.

```sh
PSXRECOMP_INC=<runtime/include do psxrecomp do port>  JOGO_INC=<pasta do jogo.h do port> \
  kit/ps1/testes/roda_testes_ps1.sh            # ~10 s; na 1a vez baixa ps1-tests e PSn00bSDK em ref/
# Tekken: PSXRECOMP_INC=referencia/Tekken3Recompiled/psxrecomp/runtime/include  JOGO_INC=ps2/runtime
```

| Parte | Programa | O que compara | Resultado em 04/12 |
|---|---|---|---|
| GTE | `gte_fuzz_kit.c` | 1100 comandos (22 tipos x 50) do `gte-fuzz`: os 64 registradores depois de cada comando, como o console leu | **1100/1100 iguais**, caminho rápido e completo |
| MDEC | `mdec_kit.c` + `compara_mdec.py` | blocos 8x8 em 4 e 8 bits (bytes do `psx.log`) e um quadro 320x240 em 15 e 24 bits (foto da VRAM) | 4/8 bits: até 1–2 de diferença (arredondamento da IDCT). Quadro: só bate com as duas opções abaixo ligadas |
| GPU | `gpu_pc/` (`shim.c`, `roda_gpu.sh`, `compara_gpu.py`) | os 11 testes `gpu/` que têm a foto da VRAM do console, rodados no desenho em **software** do kit | `texture-overflow` igual; os outros com diferenças de 1 degrau de cor e algumas de regra/recorte (ver o relatório) |

## Acessos sorteados (`fuzz_io.c`, kit 0.52.0)
Leituras e escritas sorteadas nos registradores do PS1 (GPU, SPU, CD, MDEC, timers, DMA, controle), com ASan e UBSan:
procura estouro de memória e laço sem fim quando o jogo faz algo que nenhum dos nossos jogos faz. Roda no `make test`
do modelo de port (`build/tests/fuzz_io <semente> <passos>`). O tamanho do bloco de DMA é limitado no teste, porque
um DMA sorteado de centenas de MB demora minutos.

## Rotinas nativas contra as originais (`nativo_test.c`, kit 0.57.0)
Cada rotina que o `nativo.py` traduz roda no PC ao lado do código original do jogo (num interpretador do teste), a
partir do mesmo estado sorteado. Confere cada leitura e escrita na ordem, cada chamada para fora, e no fim os
registradores, HI/LO, COP0 e GTE. Na pasta do port:

```sh
python3 ../kit/ps1/ferramentas/nativo_teste.py <EXE ou .bin> --inc $REF_INC --saida build/tests \
    tools/nativas.txt tools/nativas_overlay.txt        # as mesmas listas do Makefile; ~10 a 30 s
```
`--faltam` mostra as instruções que nenhum caso alcançou; `--prova 60` põe 60 erros de propósito, um por vez, e conta
quantos o teste acha. Não confere tempo, interrupção no meio da rotina nem o `janela.h` de verdade, e o C é
compilado para o PC: o console continua mandando. Desde a 0.58.0 o interpretador do teste e o `nativo.py` fazem o atraso de carga do
PS1; "atraso de carga: X lê o valor velho..." mostra onde o jogo depende dele: o C do psxrecomp não faz, então o par
(carga, leitura) tem de ir para `ATRASO` no `tools/jogo_transformar.py` do port.

## C comum contra o original (`c_mips_test.c`, kit 0.68.0)
O `ps1/ferramentas/compara_c_mips.py` compila o C para MIPS e roda os dois lados no `interp.c`, com memória, retorno e GTE conferidos.
Serve para função com ponteiros e tipos normais (m2c, IA, reescrita à mão); as da forma do kit são do `nativo_teste.py` e do `psyq_test`.
"igual" não é prova: ler o C contra o MIPS.

## Testes do nugget no interpretador (`nugget/`, kit 0.59.0)
O **nugget** (github.com/pcsx-redux/nugget, MIT) tem programas de PS1 que conferem CPU, BIOS, timers, DMA e CD contra valores
medidos no console. O `nugget_test.c` carrega o `.ps-exe` e roda no `interp.c` com a BIOS e o hardware do kit, no PC; o
`roda_nugget.py` roda cada caso num processo e compara com `nugget_falhas.txt` (falhas aceitas, uma linha com o motivo).

**Onde fica no PC do time**: `~/PROJETOS/_TESTES/nugget`, já compilado (commit 2d2cab6). O `make nugget` e o `make test` acham sozinhos.
A imagem de CD (741 MB) não fica guardada: sem ela os casos `cdrom/` são pulados. Para rodá-los, gere em `disco/` com o
`faz_disco.py` e apague depois. Para refazer tudo do zero:

```sh
git clone https://github.com/pcsx-redux/nugget ~/PROJETOS/_TESTES/nugget && cd ~/PROJETOS/_TESTES/nugget    # commit 2d2cab6
export PATH=$PATH:~/ps2dev/ps2dev/iop/bin
for t in timers/timers cpu/cpu; do                                # e os outros da lista PADRAO do roda_nugget.py
  make -C tests/$t PCSX_TESTS=true CC="mipsel-none-elf-gcc -Wa,-I$PWD"
done                                                              # um de cada vez: em paralelo eles se atrapalham
python3 <kit>/ps1/testes/nugget/faz_disco.py disco                # 741 MB, só para os cdrom/
make nugget                                                       # na pasta do port; ~15 s. O make test já chama se existir
```
Ficam fora da lista: `spu/spu` (não há SPU neste teste), `dma/modes`, `dma/chopping`, `dma/priority` (só imprimem medidas, sem
veredito) e `sio/reset` (dá FAIL na porta 1, a do cabo de ligação, que o kit não faz).
O relógio do teste é virtual (uma instrução, um ciclo, mais o custo da memória): serve para a ordem das coisas, não para velocidade.
`bios_libc_test.c` e `cd_resposta_test.c` guardam os pontos corrigidos sem depender do nugget.

## Opções novas do mdec.c (desligadas: o ELF não muda)
- `-DKIT_MDEC_FIM_63`: o bloco acaba ao escrever o coeficiente 63, sem precisar do FE00h, como o console. O
  codificador da Sony sempre põe o FE00h, então os vídeos do Tekken/SOTN saem iguais com ou sem; um vídeo sem ele
  (como o do teste) sai picotado sem a opção.
- `-DKIT_MDEC_ARREDONDA`: 8 → 5 bits arredondando ((x + 4) >> 3), como o console; sem ela o vídeo de 15 bits sai
  meio degrau mais escuro (49% → 94% dos valores iguais ao console).
- Ficam desligadas porque o `tests/mdec_test.c` do Tekken compara com o jeito antigo: o agente do port liga, acerta
  o teste dele e confere na bancada.

## GPU: o que o teste mostra e o que não mostra
- O `shim.c` troca a biblioteca do ps1-tests e as funções da PSn00bSDK (DrawPrim, LoadImage, PutDrawEnv, GetTimInfo,
  rand…) pelas palavras de GP0/GP1 que o console receberia, e o `main()` do teste roda no PC até N quadros.
- Mede o desenho em **software** do `gpu.c` (o que roda sem GS e a "sombra" da VRAM). **No PS2 o kit desenha pelo GS**
  (`gs_render.c`): desde a 0.60.0 os mesmos testes rodam nele com `replay/replay_gpu.sh ps1` (PCSX2 ou PS2 real).
- A foto do console tem o que já estava na VRAM fora da área do teste (ex.: `transparency` branco fora da tela):
  olhar as diferenças **dentro** da área desenhada (folha `gpu/<teste>/folha.png`: kit | PS1 | diferença).
- `clipping` sorteia as cores com `rand()`; o `shim.c` usa o `rand()` da PSn00bSDK de hoje, mas o teste foi
  compilado com uma versão antiga: as cores dos retângulos não batem (o formato sim).

## Não usado
O DuckStation do PC (build com MCP) pede assistente/aviso na primeira vez numa pasta de dados nova e não serve
sem mão humana; a referência aqui são as gravações do console do próprio ps1-tests, que é melhor.
