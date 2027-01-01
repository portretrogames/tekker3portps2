# Pendências do kit para este port

Cada item é do agente deste port: um por vez, com teste na bancada.

## Testes na bancada: modos de vídeo padrão (kit 0.17.0, 04/12/2026)

**Decisão do Guilherme para todos os ports:** o teste na bancada roda em
- **480p 4:3** e **480p 16:9**, com fotos;
- **240p 4:3**, conferido **só pelo log** (quadros/s, VRAM, erros), porque a captura UGREEN não sincroniza 240p;
- **480i 4:3**, só para **fotografar** o que o 240p desenha (mesmo tempo de quadro).

Não há 240p 16:9: o 16:9 só existe no 480p (kit 0.9.6). O ELF de verdade não muda nada.

**O que fazer neste port** (agente do port, com teste na bancada):
1. ELF de teste compilado com `-DKIT_TESTE_VIDEO=$KIT_TESTE_VIDEO` (vem do ambiente; 0 = 480p 4:3, 1 = 480p 16:9,
   2 = 240p 4:3, 3 = 480i 4:3).
2. No começo, antes de abrir o vídeo: `kit_teste_video(&video, &tela, &entrelacado)` de `kit/teste_video.h`.
   Se devolver 1:
   - usar esse modo;
   - não pedir "a imagem apareceu?";
   - não gravar os ajustes;
   - escrever `kit_teste_video_nome(KIT_TESTE_VIDEO)` no log.
3. Script de bancada: com `KIT_SEM_FOTO=1` (240p) não tirar foto, só guardar o log; usar
   `$KIT_TESTE_VIDEO_NOME` no rótulo da pasta de resultados.
4. Rodar tudo com:
   ```sh
   kit/ferramentas/bancada/matriz_video.sh -- <script de teste do port>
   ```
   Ele roda os 4 modos e mostra a tabela.

**No Tekken 3:** as telas são do kit (`ps2/runtime/telas.c`). A escolha de vídeo e a gravação dos ajustes ficam no
runtime do port; é ali que entra o `kit_teste_video`.

## Kit 0.19.0 — MDEC igual ao console (ps1-tests)

O kit/ps1 foi conferido no PC contra resultados gravados num PS1 de verdade (ps1-tests). Relatório:
`Playstation 2/_ESTUDO/estudos/teste-ps1-tests-2026-12-04.md`.

- **GTE:** 1100 de 1100 comandos iguais ao console, no caminho rápido e no completo. Nada a fazer.
- **MDEC:** o kit tem dois desvios. Nos vídeos da Sony eles não aparecem; num vídeo sem o código de fim (FE00h)
  depois do coeficiente 63 o primeiro sai picotado. Duas opções novas em `kit/ps1/mdec.c`, **desligadas**:
  - `-DKIT_MDEC_FIM_63`: o bloco acaba ao escrever o coeficiente 63, como no console;
  - `-DKIT_MDEC_ARREDONDA`: a saída de 15 bits arredonda (8 → 5 bits) em vez de cortar.
  Com as duas, o quadro de teste de 15 bits fica 94% igual ao console e nunca mais que 1 degrau (sem elas: 5%).

**O que fazer neste port** (agente do port):
1. Ligar `-DKIT_MDEC_FIM_63 -DKIT_MDEC_ARREDONDA` no build do ELF.
2. Acertar `tests/mdec_test.c`: ele compara com o jeito antigo (corte em vez de arredondamento), então passa a
   esperar o valor arredondado.
3. Conferir os vídeos na bancada (abertura e finais): não devem mudar à vista; só ficam um degrau de cor mais perto
   do console.
4. Opcional: rodar a suíte no check.sh ou à mão:
   ```sh
   PSXRECOMP_INC="$PWD/referencia/Tekken3Recompiled/psxrecomp/runtime/include" JOGO_INC="$PWD/ps2/runtime" \
     kit/ps1/testes/roda_testes_ps1.sh
   ```
   Ela baixa o ps1-tests e os cabeçalhos da PSn00bSDK numa pasta de trabalho fora do repositório
   (`$PS1_TESTES`, padrão `~/PROJETOS/_TESTES/ps1-testes`).

## Kit 0.21.0 — telas com o tema do jogo (como no Mario)

Pedido do Guilherme: as telas antes do jogo (AJUSTES, teste do vídeo, trapaças, carregando, erro, o título e a
tela de apoio com o QR) com a cara **deste** jogo, como no port do Super Mario World (cena do jogo atrás, caixas no
estilo das mensagens do jogo, a fonte do jogo, a moeda girando ao lado da linha marcada, os sons do jogo no menu).

O kit 0.21.0 traz `kit/tema.h`. Sem chamar `kit_tema()` nada muda (as telas de sempre). Nada muda no build: o
desenho do tema vai no `kit_ajustes.o`.

**O que fazer neste port** (agente do port, conferindo na bancada):
1. Montar um `KitTema` a partir de `kit_tema_padrao()` e chamar `kit_tema(&t)` antes da abertura. Quando a arte
   do jogo ficar pronta (depois de achar e ler o jogo), chamar `kit_tema()` de novo com os ganchos ligados.
2. **Arte só dos arquivos do jogador**, lida na hora (disco/ROM). Nada de imagem do jogo no repositório, no
   pacote ou no site. Antes de achar o jogo, `fundo()` devolve 0 (fica o fundo padrão, ou um desenho do port feito
   por ele, como a paisagem do Mario).
3. Ganchos:
   - `fundo(ctx, px, 320, 224, frame)`: a cena do jogo em 320 x 224 (0x00RRGGBB). Guarde pronta e só copie: é
     chamado a cada quadro. O kit escurece por cima (`escurece`, Mario usa 0 a 140).
   - `letra(ctx, latin1, &g)`: a fonte do jogo (até 16 x 16, bit 15 = coluna da esquerda; altura perto de 8 para
     caber nas linhas das telas). Precisa das acentuadas do português (á à â ã é ê í ó ô õ ú ç); as que o jogo
     não tem, desenhe no estilo da fonte (o Mario faz assim). Letra que faltar sai na do PS2SDK.
   - `icone`: quadros de até 16 x 16 de algo do jogo, girando ao lado da linha marcada.
4. Cores e caixas: `destaque`, `texto`, `caixa`, `borda`... com a paleta do jogo; `caixa_estilo`
   (`KIT_CAIXA_DUPLA` = como as caixas de mensagem), `caixa_opaca` (Mario 215), `sem_moldura = 1` e
   `contorno_texto = 1` quando há a cena atrás.
5. Fica com o port: os **efeitos sonoros do jogo** ao mexer no menu e confirmar, e a **transição** entre as telas
   (`kit_tema_iris(px, 320, 224, raio)`, como no Mario).
6. Conferir na bancada em 480p 4:3, 480p 16:9 e 240p (`matriz_video.sh`) que tudo se lê no cabo AV e que o menu
   não fica lento (o fundo é copiado a cada quadro).
7. `testes/telas_pc.c` do kit mostra como fica um tema no PC (grava as telas em PPM).

**Ideias para o Tekken 3** (o agente decide):
- Fundo: a tela de seleção de lutador ou um cenário, tirados do disco do jogador (TIM).
- Paleta preta, vermelha e dourada dos menus do jogo; caixas `KIT_CAIXA_DUPLA` escuras.
- Fonte: a dos menus do jogo; ícone: o cursor de seleção piscando; sons: cursor e confirmar do próprio jogo.
- Obs.: `ps2/tests/telas_test.c` passou a dar o 5º campo do `KitAjustesJogo` (`idioma_so_telas`, kit 0.20.0) para
  o `make test` com `-Wextra -Werror` voltar a passar; `ps2/runtime/telas.c:94` tem o mesmo inicializador (compila,
  vale 0), pode receber o `, 0` também.

## Kit 0.22.0 — modelo do PS2 no log + ideias das pesquisas de 04/12/2026

Relatórios: `Playstation 2/_ESTUDO/estudos/pesquisa-ps1-ps2-dev-2026-12-04.md` e `pesquisa-snes-dev-2026-12-04.md`.

**1. Pôr no log qual PS2 está rodando** (`kit/console.h`, só cabeçalho):
```c
#include "kit/console.h"
KitConsole pc; char linha[KIT_CONSOLE_RESUMO_TAM];
kit_console_ler(&pc);                       /* depois de iniciar o acesso a arquivos */
printf("%s\n", kit_console_resumo(&pc, linha, sizeof linha));
```
Sai, por exemplo: `PS2: BIOS 2.20 E C 2006-09-05 (ROMVER 0220EC20060905), IOP provavelmente PowerPC (SCPH-75000+)`.
Motivo: do SCPH-75000 em diante o IOP é um PowerPC imitando o processador do PS1; som, CD e memory card podem ter
tempo diferente. Com essa linha, um erro que só um jogador vê fica fácil de ligar ao modelo dele.

**2. Vídeos (ideia, precisa de bancada):** o MDEC do kit faz a conversão de cor no EE. Ela pode ir para o **IPU**
do PS2 (comando CSC), como o Simple Media System faz (640x464 em ~4 ms, em paralelo). Antes: medir quanto do quadro
do vídeo vai na conversão hoje. Se valer, a mudança é no kit (avisar), o teste é aqui.
