# CLAUDE.md — Tekken 3, port PS1 → PS2 (SLUS-00402), Retrogames

Este arquivo tem só o que é estável (arquitetura, regras, comandos, ciclo de trabalho).
O estado do projeto (versão atual, bugs abertos, o que foi testado onde) fica em
`../INSTRUÇÕES IA/LEIA-PRIMEIRO.md`; os erros já vistos e corrigidos, em
`../INSTRUÇÕES IA/erros/CATALOGO-DE-ERROS.md`. Como analisar uma rotina (Ghidra, Rizin):
`../INSTRUÇÕES IA/GUIA-ENGENHARIA-REVERSA.md`. Regras do time (Copilot, revisores, nunca
apagar sem perguntar, bancada): `~/PROJETOS/CLAUDE.md`. Este port ainda não tem
`CHECKLISTS.md` (o do SOTN serve de exemplo). Arquitetura do runtime: `ps2/docs/VISAO_GERAL.md`.

## Sobre o projeto
- **Dono:** Guilherme (Retrogames Patos de Minas). Publicado como Retrogames (`portretrogames`,
  repositório `tekker3portps2`, página em `site/`).
- **Base:** psxrecomp (mstan, PolyForm Noncommercial 1.0.0) via Tekken3Recompiled (FishB0nes98),
  clone em `referencia/Tekken3Recompiled/` (fora do git; o build usa só os headers de
  `psxrecomp/runtime/include`) + ps2sdk/gsKit + runtime PS2 nosso em `ps2/runtime/` e
  bibliotecas nossas em `kit/` (ps2-port-kit: controle, cartão, armazenamento, som, audsrv;
  e `kit/ps1/`, desde o kit 0.5.0 com **todo** o runtime de PS1: GPU/GS, CD, BIOS, IO, RAM,
  GTE, MDEC, SPU, XA/CD-DA, controle, interpretador). Em `ps2/runtime/` ficou só o que é do
  Tekken: `jogo.h` (nomes, endereços e configuração da camada PS1), `main.c`, `abertura.*`,
  `cartao_ps2.c` + `cartao_icone.h`, `nativo_ganchos.c`.
- **`kit/` é CÓPIA** da base `PORT RETROGAMES/PS2/ps2-port-kit` (desde 02/12/2026, origem em
  `kit/ORIGEM.txt`). Mudança no kit: fazer e commitar na base, depois
  `../../../ps2-port-kit/ferramentas/sincronizar.sh --sem-snes kit` aqui (e nos outros ports). Editar
  `kit/` direto faz o `check.sh` falhar. Os nomes de arquivo abaixo sem caminho podem estar
  em `ps2/runtime/` ou em `kit/ps1/`.
- **Não é emulador:** o executável do PS1 foi recompilado para C (`gerado/`, 42 arquivos +
  dispatch, **nunca editar**, fora do git) e compilado para o EE. As mudanças nele entram por
  `kit/ps1/ferramentas/transformar_gerado.py` + `ps2/tools/jogo_transformar.py` (cópia em `build/`) e por rotinas em C nativo
  (`kit/ps1/ferramentas/nativo.py`, listas `nativas.txt` e `nativas_overlay.txt`). Overlays do CD rodam
  no interpretador `kit/ps1/interp.c`.
- **Partes do runtime:** laço de despacho (`main.c`, `bios_hle.c`: BIOS e IRQ/VBlank em C);
  RAM de 2 MB e I/O (`ram.c`, `memory.c`, `io.c`, `fast_memory.h`); GPU → GS (`gpu.c`,
  `gs_render.c`, `video_gs.c`); GTE em C (`gte.c`); MDEC (`mdec.c`); CD lido do `.bin` (`cdrom.c`);
  SPU do PS1 tocada na SPU2 (`spu.c` + `kit/iop/audsrv/src/ps1spu.c`) e música XA (`som.c`);
  controle (`pad.c`); save do PS1 imitado (`cartao_ps1.c`, `cartao_ps2.c`) em `mc0:/TEKKEN3PS2`.
- **Pacote:** `tekken3.elf` (sem depuração) + `title.cfg` + `LEIA-ME.txt` em `APPS/TEKKEN3/`, montado pelo
  criador comum do kit (`kit/ferramentas/criador`, nomes em `ps2/criador/criador.json`); `make iso` = ISO para o OPL
  (o `.bin` do jogo é do usuário, não vai) + `Criar_Tekken3_PS2.html` (gravador pelo navegador).
- **Dois ramos:** `main` = versão limpa para jogar (sem log, painel nem medidas); `depuracao` =
  completa, parada na V60 (tag `V60-completa`). Correção da `main` não entra na `depuracao`
  sozinha; ao publicar, enviar os dois.
- **Para os revisores, nesta ordem (só defeito real; sem estilo; categoria sem achado =
  "nenhum"):** layout do PS1 quebrado ou endereço cru do PS1 (0x1F80xxxx, scratchpad) indo ao C
  sem tradução; DMA/GIFtag desalinhado ou cache sem flush; corrida entre threads ou DMA e CPU;
  malloc/pilha grande no laço; float/double novo em caminho quente; recompilado/nativo
  (delay slot, GTE bit a bit, página de código sujo, caminho rápido de memória); guarda removida
  (testes do `make test`, conferência do multiplicador 1); espera de hardware sem saída. O que o
  PCSX2 aceita e o console não pesa mais.

## Limites do PS2 (não extrapolar)
- EE R5900 a 294,912 MHz, FPU só simples e não-IEEE. A RAM do PS1 (2 MB) vira um array alinhado;
  o scratchpad do PS1 (0x1F800000) é emulado em `memory.c`. GS 4 MB, SPU2 2 MB.
- Meta: **60 imagens/s na luta**, ou seja, passo com desenho dentro de 16,7 ms de EE. A folga é
  pequena: o que custa ciclo em caminho quente (GTE, LW/LH, lista da GPU) se mede antes de aceitar.
  Números medidos ficam no LEIA-PRIMEIRO e no catálogo (A1).
- O CD é lido do `.bin` por pendrive (OPL, exFAT) ou por `host:`; pela rede (PS2Link) a leitura é
  síncrona e distorce o tempo: serve para ver se funciona, não para medir velocidade.
- Medida que vale: o relógio do round (cronômetro de 40 s de jogo; PS1 real: 39,12 s).

## Regras
1. **Leia antes de mexer** no LEIA-PRIMEIRO e no catálogo de erros; ao corrigir um erro novo,
   acrescente uma linha no catálogo.
2. **Nada do jogo no git nem no pacote:** `ROM/`, `*.bin`, `*.cue`, `SLUS_*`, `gerado/`,
   `referencia/` (inclui `exe/` e `ghidra_proj/`), `*.elf`, `build/`, logs. `git status` antes de
   cada commit. Arte e capturas da Namco o Claude não publica.
3. **Licença:** o psxrecomp é PolyForm Noncommercial 1.0.0, então o port é gratuito e sem fins
   comerciais. Licença dos arquivos nossos (`ps2/runtime/`, `ps2/tools/`, `kit/`): **PolyForm
   Noncommercial 1.0.0**, a mesma da base, para não haver conflito. Hoje não existe arquivo
   `LICENSE` nem cabeçalho SPDX em nenhum `.c` (conferido em `Codigo/`, `ps2/`, `kit/`); quando o
   Guilherme aprovar, criar `LICENSE` na raiz com o texto oficial e pôr
   `SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0` nos arquivos novos. Exceção:
   `kit/iop/audsrv/` é LGPL-2 (`LICENCA-LGPL-2.txt`) e mantém a própria licença. Enquanto não
   houver `LICENSE`, não declare outra licença em README, página ou arquivo novo.
4. **Português** nas respostas, nos comentários e nas mensagens de commit.
5. **Layout do PS1 é lei:** o código gerado lê as estruturas e a RAM do PS1 com os offsets e
   tamanhos originais. Em structs que o espelham use `int32_t`/`uint32_t` (`long` tem 64 bits no EE).
6. **`gerado/` e `referencia/Tekken3Recompiled/` intocados:** mudança vira arquivo nosso em
   `ps2/runtime/` (ou na base do kit, se for da camada PS1), passo do `transformar_gerado.py`
   ou rotina do `nativo.py`. O caminho rápido de memória entra por
   `-include $(KIT_PS1)/fast_memory.h` (`kit/ps1/fast_memory.h`) só nos arquivos gerados.
7. **Flags fixas:** `-O2 -G0 -DPSX_NO_DEBUG_TOOLS=1 -DPSX_NATIVE_BUILD=1`, **sem**
   `PSX_ENABLE_BLOCK_CYCLES` (triplica o código); `ps2/runtime/*.c` e `kit/ps1/*.c` compilam com
   `-Werror=undef`. Não
   trocar flag para calar aviso. O `make` para se o multiplicador 1 do EE (HI1/LO1) aparecer fora
   de `gte.o` (`build/mult1_ok`): o RTPT o usa sem o GCC saber. Não afrouxar.
8. **GTE e nativas bit a bit:** otimização do GTE ou rotina nativa tem de dar o mesmo resultado do
   caminho completo (`tests/gte_test.c`, `fast_memory_test.c`, `fast_memory_gerado_test.c`);
   mudou, rode `make test` e acrescente caso de teste.
9. **Endereço PS1 não implementado PARA com log** (de propósito, em `memory.c`): não trocar por
   "ignorar" para o jogo seguir.
10. **O PCSX2 perdoa o que o console não perdoa** (ver regras comuns). Aqui já mordeu: cópia da VRAM
    do GS não zerada (lixo verde), arredondamento de UV em sprite, IRX/ELF desalinhado. Confirmar
    no console o que for de vídeo, som, cartão ou tempo.
11. **Diga onde testou:** PCSX2, rede (`host:`) ou pendrive real; e se o ELF era limpo ou de log.
12. **Não invente API:** confira em `$PS2SDK/ee/include`, em `kit/include` e nos headers do
    psxrecomp antes de usar.
13. **Ghidra:** os nomes e comentários das funções em `referencia/ghidra_proj` foram gerados por IA
    (`~/PROJETOS/PORT RETROGAMES/ia-lote`) e são **pistas a conferir** na desmontagem/bytes do
    `SLUS_004.02`, nunca verdade. Nomes da PsyQ vindos do ghidra_psx_ldr (`funcoes.csv`, origem
    `IMPORTED`) são mais confiáveis, mas embrulhos curtos podem sair trocados.
14. **Versão nova:** `JOGO_VERSAO_NUM` em `ps2/runtime/jogo.h` (o `gerar_elf.sh` lê dali).

## Comandos
Ambiente (uma vez por terminal):
`export PS2DEV=~/ps2dev/ps2dev PS2SDK=$PS2DEV/ps2sdk PATH=$PATH:$PS2DEV/bin:$PS2DEV/ee/bin`
Tudo dentro de `Codigo/ps2/`:
- **Testes no PC (gcc):** `make test`.
- **Build:** `make -j3` → `tekken3.elf` (3–5 min se `gerado/` ou a ferramenta mudou).
  Precisa do `.bin` ao lado (`ps2/Tekken 3 (USA) (Track 1).bin`, atalho para `ROM/`) e de gsKit
  em `$PS2DEV/gsKit`.
- **Verificação rápida:** `./check.sh` (em `Codigo/`; modelo: o do SOTN). Roda `make test`,
  `make -j3` (confere `build/mult1_ok` e conta avisos do gcc) e `git status`, e sai com código
  != 0 se algo falhar ou se aparecer `gerado/`, `referencia/`, `*.elf`, `*.bin`, `*.o`, `build*/`
  ou log no status. Mostra o tamanho carregado do ELF (medido: 21,2 MB dos 32 MB; text 7,3,
  data 0,15, bss 13,8) e avisa acima de 26 MB. Não roda PCSX2 nem console: isso é à parte.
  Rode antes de cada commit.
- **Pacote (depois de cada commit):** `bash tools/gerar_elf.sh` (roda `make` e `make pacote`,
  entrega em `../../ELF OU ISO TESTE/APPS/TEKKEN3/`, guarda a versão anterior em `antigos/` e
  copia ao pendrive se montado em `/media/$USER/*/APPS/TEKKEN3`). `make pacote` sozinho deixa
  também `../tekken3.elf` e `build/pacote/Criar_Tekken3_PS2.html`.
- **Regerar `gerado/` do zero (lê o disco de `ROM/`):** `bash tools/gerar_e_compilar_ee.sh
  ~/ps2dev/ps2dev`.
- **PCSX2 (sem tela), com veredito:** `rgforge pc ps2/tekken3.elf` (foto + "TELA: PASSA|FALHA"; o
  `.bin` do jogo na pasta `ps2/`). O PCSX2 serve para comparar versões, não representa a velocidade
  do console. Antigo, ainda vale para log: `bash tools/rodar_pcsx2_linux.sh [segundos] [outro.elf]`
  (guia: `docs/PCSX2_LINUX.md`).
- **PS2 pela rede, com veredito:** `rgforge console ps2/tekken3.elf --pasta --seg 40` (abre o
  PS2LINK, foto pela captura e desliga o PS2 no fim; o vídeo de abertura é escuro: com `--seg` curto
  o veredito pode dar FALHA com o jogo rodando — ver a dica que ele imprime). Antigo:
  `bash tools/rodar_ps2_rede.sh IP_DO_PS2` → `docs/ultimo_log_ps2_rede.txt`.
- **Pendrive no console:** `docs/PS2_REAL.md`. Ferramentas de log, painel de desempenho e medida
  (`medir_pcsx2.sh`, `resumo_log.py`, `PMC`) existem só no ramo `depuracao`.
- **Bancada (PS2 real):** scripts em `~/cap_tmp` (`volta_ps2link.sh`, `luta_pendrive.sh`; detalhes
  no LEIA-PRIMEIRO). Ao terminar, `ps2ctl off`.
- **Revisão:** `~/PROJETOS/revisar.sh HEAD~1` (rodado em `Codigo/`) → `revisoes/<data>-completa.md`.

## Ciclo de cada tarefa
1. Ler os arquivos envolvidos e o catálogo de erros.
2. Plano curto (até 5 itens), os 2 maiores riscos e o que está sendo assumido.
3. Mudança pequena e no lugar certo (`ps2/runtime/`, `ps2/tools/`, `ps2/tests/`). O que for do
   kit (inclusive `kit/ps1/`) se muda e se commita na base `ps2-port-kit`; depois
   `../../../ps2-port-kit/ferramentas/sincronizar.sh --sem-snes kit` aqui e commit da cópia.
   Novidade do kit vai no `CHANGELOG.md` da base; erro do kit no `ERROS.md` da base; o resumo
   datado também em `_ESTUDO/ESTUDO_KIT_PS2_PORT.md` (regra em `~/PROJETOS/CLAUDE.md`).
4. `make test && make -j3` sem erro nem warning novo; o que for de vídeo/som/tempo, também no
   console.
5. Commit (português, com as linhas de coautoria), `revisar.sh HEAD~1`, conferir cada achado
   (descartados com o motivo), `tools/gerar_elf.sh`.
6. Atualizar o LEIA-PRIMEIRO (e o catálogo, se foi erro) e reportar: o que mudou, onde foi
   testado (PCSX2, rede ou console) e como conferir no console.

## Ferramentas comuns (03/12/2026)
Use o que está em "Ferramentas do time" no `PORT RETROGAMES/CLAUDE.md`: `rgforge` (PCSX2 e console com veredito), monitor do kit (`KIT_MARCA`, `rgmon.py`), PCSX2/DuckStation com MCP e as skills `rg-*`.
- **Monitor aqui:** o port usa o `kit.mk`. Num ELF de teste: `EE_OBJS += $(KIT_MONITOR_OBJS)`, `EE_CFLAGS += -DKIT_MONITOR`, `EE_LIBS += -lpatches`; marcar CPU do jogo, GPU→GS, SPU, CD. Comparar com o original no DuckStation.

## Pendências do kit (04/12/2026)
Ver `docs/PENDENCIAS_KIT.md`: testes na bancada nos modos de vídeo padrão (480p 4:3, 480p 16:9, 240p 4:3 pelo log; 480i só para a foto do 240p — kit 0.17.0).
