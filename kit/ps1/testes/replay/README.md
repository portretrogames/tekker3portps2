# ps1/testes/replay — os quadros do jogo redesenhados fora dele (kit 0.60.0)

Grava alguns quadros de um port (tudo o que o jogo manda para a GPU do PS1, com a VRAM do começo), redesenha com o
`gs_render.c` de qualquer versão do kit e compara a VRAM inteira, ponto a ponto. Serve para mexer no desenho sem abrir o
jogo: 24 quadros do Tekken 3 levam 15 s no PCSX2. A ideia é do Starlet (Producdevity, GPL-3), sem código dele.

```sh
R=kit/ps1/testes/replay/replay_gpu.sh
$R ps1                      # GS contra a foto da VRAM de um PS1 de verdade (ps1-tests; rode antes o gpu_pc/roda_gpu.sh)
$R referencia               # num kit bom: guarda o desenho de cada gravação
$R confere                  # depois de mexer: PASSA ou DIFERENTE, com imagem referência | agora | diferença
$R confere --kit OUTRA_COPIA_DO_KIT
$R software                 # GS contra o desenho em software do gpu.c (só informa)
```
`--console` roda no PS2 real pelo `rgforge` (fila da bancada) e aí os tempos valem: CPU por quadro e até o GS acabar.
No PS2 real use `SEG=70` para 8 quadros e `SEG=110` para o `ps1` (22 quadros). A referência do PS2 real e a do PCSX2 são separadas. Tudo fica em `~/PROJETOS/_TESTES/ps1-replay` (`$PS1_REPLAY`).
**As gravações têm dados dos jogos: nunca no git nem publicadas.**

## Leitura de volta (0.69.0)
`leitura_vram.sh [--kit PASTA] [--console]` não usa gravação: desenha pelo GS, pede a VRAM de volta como o jogo faria e confere ponto a
ponto (11 casos, com a borda da VRAM e mistura de desenho com envio da CPU).

## Gravar um jogo
Num ELF de teste do port, sem mudar o kit: compilar `grava_gpu.c` e ligar com
`-Wl,--wrap=ps2_gpu_gp0,--wrap=ps2_gpu_gp0_bloco,--wrap=ps2_gpu_gp0_imagem,--wrap=ps2_gpu_gp1,--wrap=ps2_gpu_read,--wrap=ps2_gpu_vblank`.
Ao lado do ELF, `GRAVA.TXT` com uma linha por gravação: `segundo quadros` (ex.: `70 8`, até 64 quadros). Saem `gpu0.rgp`,
`gpu1.rgp`...; copiar para a pasta das gravações com um nome (`tekken3-luta1.rgp`).

## O que não pega
- Erro antes da GPU (código do jogo, GTE, ordem dos polígonos na lista): a gravação já traz a lista errada. O atraso de
  carga da 0.58.0, por exemplo, não apareceria aqui.
- O que a cena gravada não usa. Trocar a fórmula da mistura "fundo menos frente" passou: nenhum dos 24 quadros a usa.
- Diferença entre o PCSX2 e o GS de verdade (arredondamento do UV): para isso, `--console`.
- A cópia para a TV (`gsr_exibir_em`), o vídeo de 24 bits e o tempo do resto do jogo.
- O `software` não é o PS1: o dégradé dele sai até 1 degrau diferente. A palavra final é o `ps1`.
