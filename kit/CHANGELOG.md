# Changelog — ps2-port-kit

## 0.72.0 — 01/01/2027 (criador: abertura em 640x448 feita no navegador do jogador)

Pedido do Guilherme: publicar a abertura nova do Tekken 3 como no Yu-Gi-Oh, sem nenhum vídeo do jogo no pacote.

- **`ferramentas/criador/abertura/`** (novo, veio do criador do Yu-Gi-Oh): lê o STR do disco do jogador, melhora na placa de vídeo (WebGPU,
  realesr-general-x4v3 misturada ao original), converte para MPEG-2 e grava nos mesmos setores. O formato é o do `troca_video640.c`.
- **`modelo.html` e `montar_criador.py`**: a caixa "Abertura em alta resolução" aparece se o `criador.json` tiver `"abertura"`. Sem isso a
  página é a de antes. Sem placa de vídeo, com erro ou com "Pular", vai a abertura original.
- **`testar_abertura.js`** (novo, no `make test`): o disco gravado é igual, byte a byte, ao da ferramenta em C.
- Corrigido ao trazer: C37.

## 0.71.0 — 01/01/2027 (PS1: vídeo do jogo em 640x448 pelo IPU)

Pedido do Guilherme: abertura melhorada no Tekken 3. Opcional: sem `-DKIT_VIDEO640` nada muda, e com ele o disco original segue pelo MDEC.

- **`ps1/video640.c/.h`** (novo): toca um fluxo MPEG-2 640x448 gravado nos setores de vídeo do próprio `.STR`. Leitura, ritmo e som XA são os
  do jogo. O número do quadro atravessa o descompactador do jogo num quadro mínimo do MDEC. A imagem e o anel (~4 MB) ficam nos 6 MB sem uso
  da janela de memória (`ram.h`); do malloc saem ~1,3 MB, só durante o vídeo. Depois de uma perda, volta no próximo grupo de quadros.
- **`ps1/ferramentas/troca_video640.c`** (novo): põe o `.m2v` numa **cópia** do disco, refaz EDC/ECC e recusa o que não cabe no ritmo.
- **`comum/libmpeg/`** (novo, trazido do SOTN): a libmpeg do ps2sdk com a posição da cor corrigida nos quadros P (C36).
- **`kit.mk`**: `KIT_VIDEO640_OBJS` e `KIT_VIDEO640_LIBS`. **`comum/tela_gs`, `gs_render`**: a memória de textura do GS
  é emprestada e devolvida; `tela_gs_display` e `tela_gs_desenhar_em`. Em 480p 4:3 a imagem sai em 32 bits, no meio do quadro do jogo.

**Conferido** com a abertura do Tekken 3. PCSX2: 480p, 480p 16:9, 240p e disco original. PS2 real (480p, `host:`, com som): 1942 imagens,
0 perdas, 10,4 ms por imagem em média e 14,5 no pior caso (o quadro dura 50 ms). Cor contra o ffmpeg em 5 quadros: diferença média de 0,5
nível, máxima 8. Som: atraso acumulado de 0,07 a 0,33 s em 95 s pela rede, contra 0,20 s do port anterior. Falta: pendrive e 240p no console.

## 0.70.0 — 31/12/2026 (revisão do kit inteiro)

Pedido do Guilherme: revisar tudo, tirar código repetido, corrigir erros e deixar mais rápido onde desse. Erros: `ERROS.md`, "revisão do
kit inteiro". Traz também a mudança de 30/12 do Tekken 3 e dos Crash (soma de 64 bits no lugar da cópia do código do jogo).

- **`ps1/psyq.c`**: funções de matriz sem repetição. Na luta do Tekken 3 (PCSX2), 110,9 µs por passo contra 191,6 µs do código
  recompilado. Resultado igual ao original em 6 jogos (`psyq_test`).
- **`ps1/io.c`, `gpu.c`, `cdrom.c`, `memory.c`**: K2, K3, K4, K15, C32, C33 e C34. Preenchimento e cópia da VRAM por linha; DMA do CD em bloco.
- **`ps1/ferramentas/disco_iso.py`** (novo): um leitor de disco só; havia quatro iguais. A lista de comandos do GTE também é lida num lugar só.
- **Tirado**: funções de `ram.c` que só o teste usava, avisos e macros sem uso, gancho do Tekken no modelo, segunda cópia do QR do Pix.
- **`ps2_som_xa(setor)`** perdeu o segundo parâmetro (`xa_ligado`): quem decide agora é o `cdrom.c`. Port com `som.c` próprio precisa ajustar.
- **Modelo**: tema do disco desligado até trocar as posições (C35).

**Conferido**: testes do Tekken 3, dos três Crash e do modelo; ps1-tests, nugget e gravações da GPU com o mesmo resultado de antes;
ferramentas com a mesma saída em três discos. **PS2 real**, 3.600 quadros da luta do Tekken 3 por rodada: kit 0.66.0 com 13,7 e 13,4 ms
de trabalho por quadro, este com 12,1 e 13,3 ms; nenhum quadro atrasado nos dois. As lutas são sorteadas: vale como "não ficou mais
lento", não como ganho medido. O `modelos/` e o SNES não foram ao console.

## 0.69.0 — 31/12/2026 (PS1: imagem que o jogo lê de volta da VRAM)

Pedido do Guilherme (item 3 da lista de 31/12). Achado no estudo do Micro Machines V3.

- **`ps1/gpu.c`**, `sombra_do_gs`: quando o jogo pede de volta um pedaço da VRAM (GP0 C0h a DFh, a `StoreImage`), os pontos que o GS
  desenhou vêm do GS antes da leitura. Antes o jogo recebia a cópia velha da RAM, sem o desenho. Só busca os pontos vencidos: ler de
  novo sem desenhar no meio não custa nada. Se a leitura do GS falhar, fica como antes.
- **`ps1/testes/replay/leitura_vram.sh`** (novo): 11 casos, no PCSX2 ou no PS2 (`--console`). O kit anterior erra 9; este acerta os 11.
- **Custo**: só em quem lê a VRAM. No PS2 real, 64x32 em 0,19 ms, 320x240 em 5,4 ms e a VRAM inteira em 10,9 ms.
- **PS2 real**: os 11 casos passam. Tekken 3, Crash 2 e Crash 3 na mesma velocidade de antes; nos trechos rodados (luta e demonstrações)
  nenhum deles lê imagem da VRAM.
- **`ps1/testes/bios_libc_test.c`**: casos de tamanho negativo em `memcpy`, `memset`, `memmove`, `bcopy` e `bzero`. O kit já estava certo
  (o tamanho é tratado no começo de `bios_libc_a0`); o defeito anotado no estudo do Micro Machines V3 não existe. Só o teste entrou.

## 0.68.0 — 31/12/2026 (ferramentas de PC para conferir código, discos e som)

Pedido do Guilherme: juntar no kit os scripts nossos feitos nos estudos de 31/12. São só ferramentas de PC: **nada muda no ELF dos
ports**. (A 0.67.0 está no ramo `links-29-12`, ainda fora da `main`.) Código nosso, sem nada do m2c (GPL-3) nem do mkpsxiso (GPL-2).

- **`ps1/ferramentas/confere_gerado.py`**: o que o psxrecomp deixou de fora (função sem entrada, com quem aponta para ela; tabela de
  ponteiros sem entrada) e quanto dado virou código. O `novo_port_ps1.sh` roda no fim da etapa `gerar`.
  Com `--nativas tools/nativas.txt`, o que o `nativo.py` já traduz deixa de aparecer como falta (no Crash 2 e no 3 sumiram 3 falsos).
- **`ps1/ferramentas/compara_c_mips.py`** (com `ps1/testes/c_mips_test.c`): executa um C comum e o código original do jogo no
  interpretador do kit, com as mesmas entradas, GTE incluída. Para rascunho do m2c, resposta de IA e função reescrita à mão.
- **`ps1/ferramentas/marcas_montador.py`**: faixa de versão do ASPSX pelas marcas que ele deixa no executável.
- **`ferramentas/novo_port_ps1/disco_ps1.py`**: mapa do disco com o tipo real dos arquivos (roda na etapa `preparar`), troca de arquivo
  no lugar com EDC/ECC refeitos e conferência dos setores.
- **`ferramentas/novo_port_ps1/xa_disco.py`**: lista as faixas XA e grava em WAV.
- **`ferramentas/compara_asm.py`**: o que mudou no código de máquina do EE entre duas compilações (usa o asm-differ instalado no PC).
- **`ps1/ferramentas/psyq_ia.py`**: o aviso do `--rascunho` agora diz os 4 erros que o m2c comete e que, na dúvida, vale o MIPS. O ganho do aviso novo não foi medido (o lote do qwen4 com emulador aberto levava 2 min por função e foi parado).

**Conferido**: `testar_ferramentas.py` com casos novos; `confere_gerado.py` no Tekken 3 e nos três Crash; EDC/ECC iguais em 293 setores
do Yu-Gi-Oh e 157 do Tekken 3; XA de duas faixas igual byte a byte ao ffmpeg; `compara_c_mips.py` acusou as 4 funções do Tekken 3
que já se sabia erradas. Das 84 que o estudo do m2c dava como iguais, ele acusou mais 10: nas 10 o rascunho perde a largura ou o sinal da leitura.

## 0.66.3 — 31/12/2026 (criador com mais de uma edição do port)

Pedido do Guilherme: o criador do SOTN oferecer inglês ou português.

- **`ferramentas/criador/`**: `"edicoes"` no `criador.json`, `montar_criador.py --edicao ID=ELF` e `criar.js --edicao ID`. A página ganha a
  escolha no passo 2. Sem `edicoes`, nada muda na página dos outros ports. Só ferramenta de PC: não muda nada no ELF.

## 0.66.2 — 30/12/2026 (psyq_ia.py fala com o Mistral 5 Nano)

Pedido do Guilherme: Mistral local na equipe, como nova tentativa nas funções difíceis.

- **`ps1/ferramentas/psyq_ia.py`**: `--modelo mistral` (antes: `mistral liga`), 2 tentativas, sempre com raciocínio curto. Nenhuma função
  nova em `ps1/psyq.c`: não muda nada no ELF dos ports.
- **Medido**: 13 das 24 funções que o qwen4 errou; com o `--rascunho` do qwen4, 18 das 24. Tabela: `ps1/ferramentas/PSYQ_IA.md`.

## 0.66.1 — 29/12/2026 (psyq_ia.py: segunda passada com o m2c)

Pedido do Guilherme: ferramenta que ajude a IA local nos ports.

- **`ps1/ferramentas/psyq_ia.py`**: `--rascunho` põe no pedido a função traduzida para C pelo m2c (por regras, sem IA). Para a lista do
  que o qwen4 já errou. Nenhuma função nova em `ps1/psyq.c`: não muda nada no ELF dos ports.
- **Medido**: 10 de 24 funções, contra 3 de 24 repetindo sem o rascunho. Na primeira passada não ajuda (22 contra 23 de 44) e no Coder
  atrapalha nas fáceis (35 contra 39 de 40): por isso é opção, não padrão. Tabela: `ps1/ferramentas/PSYQ_IA.md`.
- Instalação no PC: `uv tool install 'm2c @ git+https://github.com/matt-kempster/m2c.git@c632946'`.

## 0.66.0 — 28/12/2026 (PS1: lista de desenho e RTPT mais rápidos)

Pedido do Guilherme: passar para o kit a otimização de desenho medida no Tekken 3.

- **`comum/gs_render.c`**, `gsr_poligono_pk`: X e Y juntos em MMI, cada qword da fila gravado com um `sq`, RGBAQ uma vez só na cor
  chapada, chave sem `memcmp`. Só na camada `ps1/` (`GSR_COM_GPU_PS1`); quem desenha por `psyz/` segue com a versão antiga, e só
  ganha a cor chapada do `gsr_poligono`.
- **`ps1/gpu.c`**: cópia de VRAM de uma área para ela mesma, sem máscara, não faz nada; o estado vai para o `gs_render.c` sem cópia
  (union conferida por `_Static_assert`).
- **`ps1/gte.c`**: RTPT (`gte_k_280030`) em MMI, 848 bytes em vez de 3.268; os casos raros voltam para o C (`gte_c_280030`). O
  autoteste do boot confere os dois e, com qualquer diferença, desliga o MMI.
- **`ps1/io.c`**: `pref` do próximo nó da lista de desenho (ganho sozinho não medido).

**Medido no PS2, no estudo** (cópia de teste, mesma luta alternando o código): trabalho por quadro de 16,25 para 13,27 ms e de 15,25
para 12,71 ms; quadros perdidos de 129 para 2 em 3.600. Números: `_ESTUDO/estudos/tekken3-desenho-2026-12-28`.

**Conferido ao entrar no kit**: replay do Tekken 3 igual à referência em 4 gravações no PCSX2 e 2 no PS2; ps1-tests igual ao kit
anterior; RTPT igual ao C em 200.000 estados no PCSX2. Os três Crash 16:9, numa cópia, compilam e chegam às
telas de abertura do jogo no PCSX2 com estes arquivos, mas não foram jogados nem testados no PS2. Só o Tekken 3 (V64) recebeu esta versão.

## 0.65.1 — 28/12/2026 (psyq_ia.py fala com o Neutrino-2)

Pedido do Guilherme: integrar o Neutrino-2 local ao time, para usar com o Ghidra aberto.

- **`ps1/ferramentas/psyq_ia.py`**: `--modelo neutrino` (comando `neutrino`, porta 8350), com as mesmas tentativas do qwen4. Nenhuma função
  nova em `ps1/psyq.c`: não muda nada no ELF dos ports.
- **Medido** nas 44 funções que o Coder errou, modo compacto, 2 tentativas sem raciocínio: 14 certas, contra 20 do qwen4. Quando usar
  cada um: `ps1/ferramentas/PSYQ_IA.md` e `~/PROJETOS/_EQUIPE/LEIA-ME.md`.
- Prova do comando com EXE e exemplos do Tekken 3: 5 de 5 funções iguais às originais.

## 0.65.0 — 27/12/2026 (PS1: mais 50 funções Psy-Q em C)

Pedido do Guilherme: listar as funções Psy-Q que faltam em cada jogo e rodar o lote com a IA local.

- **`ps1/psyq.c`**, 50 nomes novos:
  - matrizes: `RotMatrix`, `RotMatrixYXZ`, `RotMatrixZYX`, `RotMatrixZXY`, `RotMatrixY`, `RotMatrix_gte`, `RotMatrixZYX_gte`,
    `RotMatrixYXZ_gte`, `CompMatrix`, `ApplyMatrixLV`, `ApplyRotMatrixLV`, `gte_apply_matrixl`, `gte_apply_matrixll`, `gte_read_lc`;
  - vértices e cor: `RotTransPers4`, `RotAverageNclip3`, `RotAverageNclip4`, `RotAverageNclipColorCol3`, `NormalClipS`, `ColorMatCol`,
    `gteMIMefunc`, `SetIR0`, `SetData32`, `SetDQA`, `SetDQB`;
  - contas: `SquareRoot0`, `SquareRoot12`, `InvSquareRoot`, `sin_1`, `rcos`, `csincos`, `catan`;
  - primitivas: `SetDrawLoad`, `SetDrawMode`, `get_mode`, `get_ce`;
  - som: `_spu_2pitch`, `_spu_note2pitch`, `_spu_pitch2note`, `_SsUtResolveADSR`, `_SsUtBuildADSR`;
  - CD e memória: `CdPosToInt`, `CdIntToPos`, `DsPosToInt`, `DsIntToPos`, `parcpy`, `rescpy`, `mem2mem`, `toupper`, `tolower`.
- `MargePrim`, `get_ofs` e `get_cs` passam a servir também às outras versões da biblioteca (SOTN, Crash 1 e 3, Tekken 3, Yu-Gi-Oh).
- **`ps1/testes`**: mais instruções no interpretador (`add`, `sub`, `srav`), entradas novas e câmera de jogo no sorteio (`ERROS.md` C28).
- **Autoria**: lote de 48 funções: o `qwen2.5-coder:7b` acertou 5 (26 min) e o `qwen4`, nas 43 que sobraram, 18 (44 min; 11 delas só na
  tentativa com raciocínio). O Claude escreveu a versão do kit das 48 a partir do MIPS, inclusive das que a IA local acertou.

**Conferido só no PC** (ASan e UBSan), iguais às originais: Tekken 3 88 funções, Crash 1 52, Crash 2 56, Crash 3 33, SOTN 114,
Yu-Gi-Oh 96. Erros plantados por amostra: os que passaram foram lidos e não mudam o resultado, fora casos de borda que o sorteio
raramente alcança. Compila para o EE sem aviso, com 43 KB a mais (127 KB no total). Nada rodou no PCSX2 nem no PS2, a velocidade no
jogo não foi medida e nenhum port recebeu esta versão.

**Velocidade (28/12)**: no Tekken 3 esta versão não poupa tempo; as 9 funções novas usadas na luta somam 6 a 10 us a mais por passo
(PCSX2, `ERROS.md` C29). SOTN e Yu-Gi-Oh não usam a camada `ps1/`: os números deles acima são só do teste.

**Ainda fora**: funções que chamam outras (a maioria), as que falam com o hardware (CD, SPU, contadores, controle), as de eventos e as
da LIBGS que montam listas de desenho (`GsSortOt`, `GsSortFastSprite`...).

## 0.64.0 — 27/12/2026 (PS1: mais 14 funções Psy-Q em C; psyq_ia.py fala com o qwen4)

Pedido do Guilherme: integrar o Qwen4 35B-A3B local ao time e conferir as 14 funções de `_TESTES/ia-local/novas` que faltavam.

- **`ps1/psyq.c`**: entraram `memchr`, `memmove`, `strncpy`, `MargePrim`, `SetDrawMove`, `GetDrawEnv`, `get_cs`, `get_ofs`, `get_tw`,
  `gte_scale_matrix`, `ScaleMatrixL`, `RotMatrixX`, `RotMatrixZ` e `RotTransPersN`. Os rascunhos estavam certos; foram reescritos mais
  curtos. A `gte_read_lc` segue fora (`ERROS.md` C25).
- **Endereço do jogo**: `GetDrawEnv`, `get_cs`, `get_ofs`, `RotMatrixX` e `RotMatrixZ` vinham com o endereço de um jogo só. Agora ele sai das
  instruções da original (`fixo()`), como no `ClearOTag`.
- **`ps1/ferramentas/psyq_ia.py`**: `--modelo qwen4` (porta 8340, formato OpenAI): 2 tentativas sem raciocínio e 1 com (`--pensa`).
  Espera a placa esfriar a partir de 84 °C. **`PSYQ_IA.md`**: o segundo modelo agora é o qwen4.
- **`ps1/testes/psyq_test.c`**: sorteios nos limites da tela, escala 4096 e fim do sorteio que saía do scratchpad (`ERROS.md` C27).

**Conferido só no PC** (ASan e UBSan): Tekken 3 66 funções, Crash 1 47, Crash 2 49, Crash 3 24, SOTN 87, Yu-Gi-Oh 63, todas iguais às
originais. De 594 erros plantados nas 14, 547 foram pegos; dos 47 que passaram, 4 eram casos de limite, que o sorteio novo cobre (um
deles, no limite de x da `get_cs`, só de vez em quando); os outros não mudam o resultado. Compila para o EE sem aviso, com 12 KB a mais. Nada rodou no PCSX2
nem no PS2, e nenhum port recebeu esta versão.

## 0.63.0 — 27/12/2026 (PS1: bcopy e MulRotMatrix em C; ordem dos modelos locais)

Pedido do Guilherme: conferir as 11 funções de `_TESTES/ia-local/novas` e anotar qual modelo usar primeiro.

- **`ps1/psyq.c`**: entraram `bcopy` (Yu-Gi-Oh; nos Crash ela é chamada da BIOS) e `MulRotMatrix` (SOTN), do `qwen3.5:9b`. O `bcopy`
  usa o `copiar()` do `memcpy` no lugar do laço byte a byte do modelo, com o mesmo resultado.
- **As outras 9** são as da 0.62.0, testadas de novo: 6 já entraram lá, `RotAverage3` e `SetDefDispEnv` já estavam na 0.61.0 e a
  `gte_read_lc` continua reprovada.
- **`ps1/testes/psyq_test.c`**: as cópias (`bcopy`, `memmove`) agora recebem ponteiro nulo, sobreposição e scratchpad (`ERROS.md` C26).
- **`ps1/ferramentas/psyq_ia.py`**: pede a resposta sem raciocínio (`think: False`). **`PSYQ_IA.md`**: ordem dos modelos.

**Conferido só no PC** (ASan e UBSan): Tekken 3 61 funções, Crash 1 45, Crash 2 45, Crash 3 21, SOTN 79, Yu-Gi-Oh 55, todas iguais às
originais. De 146 erros plantados nas 2 novas, 138 são pegos; os outros 8 dão o mesmo resultado. Compila para o EE sem aviso. Nada
rodou no PCSX2 nem no PS2, e nenhum port recebeu esta versão.

## 0.62.0 — 27/12/2026 (PS1: mais 6 funções Psy-Q em C; psyq_test varia as variáveis fixas)

Pedido do Guilherme: conferir 9 funções escritas por outros modelos locais (`ornith-1.5:9b` e `mimo-v2.6:9b`) e juntar só as certas.

- **`ps1/psyq.c`**: entraram `SetDrawTPage`, `ReadGeomOffset`, `NormalColorDpq3`, `RotColorDpq`, `ApplyMatrixSV` e `SetMulRotMatrix`.
  Na `RotColorDpq`, uma leitura da pilha voltou para antes da gravação, como na original.
- **Fora**: `gte_read_lc` (errada, `ERROS.md` C25); `RotAverage3` e `SetDefDispEnv` (certas, mas já estavam no kit desde a 0.61.0).
- **`ps1/testes/psyq_test.c`**: o que a original lê de endereço fixo ganha valores sorteados em metade dos sorteios.
- O `SetDrawTPage` do Crash 1 é outro corpo (chama outra função): o `psyq_lista.py` deixa de fora.

**Conferido só no PC** (ASan e UBSan): Tekken 3 61 funções, Crash 1 45, Crash 2 45, Crash 3 21, SOTN 78, Yu-Gi-Oh 54, todas iguais às
originais. De 457 erros plantados nas 6, 456 são pegos; o outro dá o mesmo resultado (registrador 15 da GTE). Compila para o EE
sem aviso. Nada rodou no PCSX2 nem no PS2, e nenhum port recebeu esta versão.

## 0.61.0 — 27/12/2026 (PS1: 40 funções Psy-Q a mais em C, com a IA local; psyq_test mais exigente)

Pedido do Guilherme: usar o Qwen 2.5 do Ollama onde o resultado possa ser conferido. Números e limites: `ps1/ferramentas/PSYQ_IA.md`.

- **`ps1/psyq.c`**: 40 funções da LIBGTE e da LIBGPU que faltavam. Rascunho do modelo local, lido e
  conferido contra o original. **Nos jogos de hoje aparecem 5**: `SetDefDispEnv`, `SetPriority`, `SetDrawStp`, `SetBlockFill` e
  `ReadSZfifo3`. As outras (`RotTransPers3`, `RotAverage4`, `NormalColorDpq`...) servem aos próximos ports de PS1.
- **`ps1/ferramentas/psyq_ia.py`** (novo): pede a função ao modelo, compila, testa (dentro do `bwrap`: disco só leitura, sem rede) e só guarda o que for igual à original.
- **`ps1/testes/psyq_test.c`**: avisa instrução da original que nunca rodou; entradas por função (`psyq_entradas.h`); metade dos sorteios com
  números pequenos (com 32 bits a GTE satura e esconde operando trocado); saída em cima da entrada; endereço desalinhado
  para o teste. De 600 erros plantados nas funções novas, 596 são pegos; os 4 restantes dão o mesmo resultado (registradores 14 e 15 da GTE).

**Conferido só no PC** (ASan e UBSan): Tekken 3 59 funções, Crash 1 45, Crash 2 44, Crash 3 20, SOTN 77, Yu-Gi-Oh 52, todas iguais às originais. O
`psyq.c` compila para o EE sem aviso. Nada rodou no PCSX2 nem no PS2. Nenhum jogo muda até o port copiar este kit e refazer o
`tools/psyq.txt`; ganho de velocidade não medido, e não se espera que apareça. Custa uns 35 KB no ELF.

## 0.60.0 — 25/12/2026 (PS1: quadros redesenhados fora do jogo; textura do 3D no lugar certo)

Vem do estudo do Starlet (link do Guilherme): só a ideia do "replay", nenhum código. **Muda a imagem de todos os ports de PS1
e dos que usam o `comum/gs_render.c` (SOTN, Yu-Gi-Oh)**. Causas e números: `ERROS.md`, C22.

- **`ps1/testes/replay/`** (novo): grava os comandos da GPU de um port, redesenha com qualquer versão do kit (PCSX2 ou PS2
  real), compara ponto a ponto com uma referência e mede o tempo por quadro. `replay_gpu.sh ps1` compara o desenho do GS
  com a foto da VRAM de um PS1 de verdade; antes só o desenho em software era comparado.
- **`comum/gs_render.c`**: meio texel no U/V de todo polígono com textura, como o PS1; a conta por quadrilátero saiu.
  Textura de 15 bits a partir da página: não quebra mais na borda direita da VRAM e respeita a janela (E2). Sprite
  espelhado (bits 12 e 13 do E1), que era ignorado.
- **`ps1/gpu.c`** (software): cobertura medida no canto do ponto, meio texel e U ímpar no espelhado, como o PS1.

**Conferido no PS2 real**: luta do Tekken 3 redesenhada com o kit antigo e com este (C22). Tempo de CPU por quadro: 3,92 ms antes,
3,98 ms agora (média de 8 quadros de luta, 8 posições da pilha).

- **`gsr_ler`**: travava no PS2 real com tamanho que não é múltiplo de 128 bytes e logo depois de um desenho grande (C23). O port do Yu-Gi-Oh usa essa rotina.

## 0.59.0 — 24/12/2026 (PS1: testes do nugget no interpretador, BIOS, CD-ROM)

Pedido do Guilherme ("estudar e fazer de tudo pra deixar os ports perfeitos"). Os testes do **nugget** (pcsx-redux/nugget,
MIT, commit 2d2cab6), feitos para conferir emulador contra o console, rodam agora no PC dentro do interpretador, da BIOS e
do hardware do kit. Corrigido só o que um jogo pode sentir. Causas e casos: `ERROS.md`, C21. Testado no PC,
no PCSX2 e no PS2 real com Crash 1, 2 e 3 e Tekken 3: iguais ao kit que cada port usava (fim desta seção).

- **`ps1/bios_libc.h`** (novo, usado pelo `bios_hle.c`): heap da BIOS (malloc, free, calloc, realloc, InitHeap), textos, memória,
  números, `qsort`/`bsearch`/`lsearch`. Contagem negativa ou ponteiro nulo já não trava nem lê fora. Aceita ponteiro do scratchpad.
- **`ps1/bios_hle.c`**: threads (OpenThread, CloseThread, ChangeThread), timers da BIOS (B0:02 a 06), heap do kernel, SetConf/GetConf;
  EnableEvent descarta a entrega antiga; função do evento só no modo 1000h; SysDeqIntRP devolve o elemento retirado. O `printf`
  da BIOS (A0:3F) sai no log só com `PORT_DIAG` ou `KIT_BIOS_AVISO`.
- **`ps1/cdrom.c`**: a resposta continua legível depois do ack; comando dado durante uma busca responde antes do fim dela; leitura
  no meio da busca cancela o aviso dela; repetir o mesmo Setloc + ReadN não adia o setor; o motor volta depois do Stop; BFRD ligado
  antes da leitura; **disco com mais de 268.934 setores (603 MB) lido até o fim**.
- **`ps1/interp.c`**: LWL/LWR também têm atraso de carga. **`ps1/io.c`**: o timer 2 parado não conta mais.
  **`ps1/stubs.c`**: EnterCriticalSection desliga também o IM2; syscall 0 não faz nada em vez de parar o jogo.
- **`ps1/testes/nugget/`**: `nugget_test.c`, `roda_nugget.py`, `faz_disco.py` e `nugget_falhas.txt` (as falhas aceitas, com o
  motivo de cada uma). No modelo, `make nugget`; o `make test` roda junto se o nugget estiver compilado em `$(NUGGET)`.
- **`ps1/testes/bios_libc_test.c`** e **`cd_resposta_test.c`**: os mesmos pontos sem precisar do nugget; entram no `make test`. O do CD inclui Pause, Stop, SeekL e ReadN novo com a leitura andando, com e sem INT1 à espera de ack.

**Números**: 385 casos julgados, 210 passam, 175 ficam na lista aceita (87 deles são de `cdrom/commands`: argumento errado,
faixas que o disco de teste não tem, tempo mecânico do drive). A velocidade do kit não mudou.

**O que muda nos jogos**: nenhum defeito conhecido foi ligado a isto. Dos nossos discos, o Crash 3 usa o heap da BIOS. Os discos
atuais têm até 268.934 setores, então a mudança de tamanho não os alcança.

**Nos jogos (PS2 real, 24 e 25/12, antes e depois)**: Crash 3 28,6 e 28,6 quadros/s (abertura) e 26,9 e 26,9 (demonstrações); Crash 1
25,4 e 25,4; Crash 2 28,0 e 28,0; luta do Tekken 3 46,1 e 46,3 passos/s. Nenhum aviso novo no log. Pause no meio da leitura
aconteceu nos quatro; Stop e busca nova com a leitura andando, só no teste do PC. Falta ouvir música e fala, e gravar no memory
card. Fotos: `_ESTUDO/estudos/kit059-nugget-jogos-2026-12-25`.

## 0.58.0 — 24/12/2026 (PS1: atraso de carga)

Vem do estudo da AntStation (24/12): os testes de instruções dela acharam dois lugares em que o kit não fazia o atraso de
carga do PS1 (a instrução logo depois de um `lw`/`mfc2` ainda lê o valor velho). Detalhes: `ERROS.md`, C20.

- **`ps1/interp.c`**: a cada 256 instruções o interpretador entregava a carga pendente uma instrução antes da hora. Agora
  espera a próxima instrução sem carga pendente.
- **`ps1/ferramentas/nativo.py`**: faz o atraso de carga nas rotinas nativas. O caso que não traduz sai com aviso.
- **`ps1/ferramentas/transformar_gerado.py`**: `ATRASO` no `tools/jogo_transformar.py` do port, para o C do psxrecomp.
- **`ps1/testes/nativo_test.c`**: o interpretador do teste também faz o atraso; com o `nativo.py` antigo o teste falha.

**O que muda nos jogos**: Tekken 3, dois testes (ver C20). Crash 1, 2 e 3: o C das rotinas nativas sai igual byte a byte.
No Crash 2 o `nativo.py` avisa de 4 pontos (`jr ra` logo depois de `lw ra`) e o `nativo_teste.py` acusa a região 0 por causa
deles: ver C20, em aberto. Não testado no PS2 real.

## 0.57.0 — 24/12/2026 (PS1: conferir rotina nativa, achar base de overlay e teste de boot de verdade)

Pedido do Guilherme depois dos estudos de 24/12 (psx-recomp-skills, PCSX-Redux/OpenBIOS): "pode usar tudo que for
necessario para nosso kit". Entrou o que cobre uma falta real do kit. Só ideias; nenhum código copiado.
**Os jogos não mudam**: o código nativo gerado do Tekken 3 e do Crash 1 sai igual byte a byte; o do Crash 2 e do 3 só
ganha as saídas de fim de faixa do C19 (3 e 2 linhas). Nada aqui foi rodado no PS2 real.

**`ps1/ferramentas/nativo_teste.py`** (+ `ps1/testes/nativo_test.*`) — roda cada rotina de `nativas.txt` e
`nativas_overlay.txt` contra a original do disco, com milhares de estados sorteados, e compara registradores, memória,
GTE e chamadas. Diz a porcentagem de instruções exercitadas: o que não foi exercitado não foi conferido. Entra no
`make test` do modelo.
Tekken 3: 12 rotinas iguais (99 a 100% das instruções). Crash 2: 1 região, Crash 3: 3 regiões, iguais (99 a 100%). Com
100 erros postos de propósito (`--prova 100`), achou 93; os 7 que passaram parecem trocas sem efeito, não conferidas
uma a uma. Achou um erro do tradutor (`ERROS.md`, C19).

**`ps1/ferramentas/achar_base.py`** — lê o `.bin` do disco, acha os arquivos com código e calcula o endereço de carga pelos
destinos das chamadas. Diz "certa" ou "duvidosa". Conferido no SOTN (estágios, DRA, RIC e servos) e no overlay do Tekken 3.
Arquivo com vários códigos juntos (WEAPON do SOTN) sai "duvidosa".

**`tools/teste_boot.sh`** (modelo) + **`ferramentas/novo_port_ps1/conferir_boot.py`** — compila o ELF de diagnóstico, roda
no PCSX2 e julga pelo log do jogo, não pela foto: `PASSA` (chegou ao estado pedido), `VIVO` (roda, sem estado para
conferir) ou `FALHA` com o motivo. Num port gerado do zero com o disco do Yu-Gi-Oh FM, a foto dava "TELA: PASSA" com o
jogo sem começar; este deu FALHA. Com um valor que o próprio jogo grava ao começar, deu PASSA; pedindo outro valor, não. O estado é uma palavra da RAM do jogo (`JOGO_DIAG_ESTADO` no `runtime/jogo.h`).

**Corrigido** (`ERROS.md`, C19): região nativa com mais de uma faixa, endereço de carga fixo no `nativo.py`, endereço do
Crash no diagnóstico do modelo, `--id` com número no gerador de port. **Registrado** (K15): entrega de setor XA diferente
do psx-spx, sem defeito conhecido.

**Ficou de fora**: funções de BIOS da OpenBIOS (nenhum jogo atual pede) e o analisador de WAV (a bancada não grava som).

Testes: `make test` do port gerado do zero e `ferramentas/novo_port_ps1/testar_ferramentas.py`.

## 0.56.0 — 24/12/2026 (SNES: corrida lisa a 60 e mistura de cor com MMI)

Pedido do Guilherme depois da varredura de 24/12 (`_ESTUDO/estudos/novidades-snes-2026-12-24.md`). Dois arquivos
novos em `snes/`, só `.h` (static inline): **quem não inclui não ganha um byte e o jogo não muda**. Escritos do zero
(zlib). Nenhum port usa ainda: cada agente liga no seu, com teste jogando.

**`snes/suaviza.h`** — imagem intermediária para jogo que só muda a tela a cada 2 a 4 quadros. Guarda os dois
últimos estados (OAM crua e rolagem das camadas) e devolve um estado no meio do caminho para o DESENHO; o jogo, a
física e o som não mudam. Período medido sozinho; corta em troca de cena; objeto novo acompanha o chão; carro que
passa a ser desenhado espelhado anda inteiro (peça por peça ele se fechava no meio). Atraso de período - 1 quadros
(33 ms no Rock n' Roll Racing).
Conferido no PC com a ROM do RnRR: a corrida muda a imagem 100 vezes a cada 300 quadros (20 por segundo). Tirando um
estado do jogo a cada três e pedindo o do meio, a câmera erra 0,33 ponto por eixo (repetindo a imagem erra 8,89) e
os OBJ 0,75 em média (repetindo, 2,05). Em 2 jogadores, metade de cima: câmera 0,49 contra 6,43. O fundo saiu
igual, ponto a ponto, ao que o jogo mostrou de verdade em 45 trocas de estado de 1 jogador, inclusive nas bordas.
O que sobra de erro nos OBJ é batida e tremor (o jogo vai e volta em um passo).

**`snes/mistura.h`** — soma, subtração e metade do SNES em linhas BGR555, 8 pontos por vez no EE. Para as linhas que
ficam no desenhador do EE. 4,9 milhões de contas contra a conta canal por canal, 0 erros, no PC e no PS2.

PS2 da bancada (24/12, EE a 295 MHz), 224 linhas de 256 pontos: soma 410 µs (ponto a ponto 2.532), soma com metade
316 (2.338), subtração 438 (2.532), subtração com metade 486 (2.921): 5 a 7 vezes mais rápido. `suaviza.h` com os 128
OBJ, pior quadro: 59 µs com a imagem repetida, 118 µs com estado novo, 547 µs com a lista de OBJ toda trocada.
Só o PS2 mostrou um erro na primeira versão da mistura (valores de 128 bits passando pelo C): `ERROS.md`, C16.

Testes: `snes/testes/teste_suaviza.c` (também mede com um traço do jogo), `teste_mistura.c`, `teste_ps2.c`.

## 0.55.0 — 23/12/2026 (o disco e o som não param mais o jogo; saltos do jogo sem o laço de despacho nem switch)

Pedido do Guilherme no Crash Collection: "continua no máximo". Tudo aqui é opção que o port liga; sem ligar, o
código gerado e o comportamento são os de antes (o `nativo.c` do Crash 3 sem a opção nova sai igual byte a byte).
Medido no PS2 real, com o `medir.elf` do port.

**Disco sem parar o jogo** (`ps2_cdrom_sem_espera = 1`, `ps1/cdrom.c`). Na leitura fora da sequência (o jogo
mudou de lugar no disco: pedaço de fase, de fala) o `ler_setor` pedia o bloco de 32 setores e esperava com o
jogo parado; no USB 1.1 são uns 100 ms por busca. Agora o pedido sai na hora do comando de leitura
(`comecar_leitura`) e o setor só é entregue quando os dados chegaram (`ler_pronto`): para o jogo é um drive que
demora um pouco mais para achar o lugar. Quem espera o IOP é uma thread só para ler (`fio_corpo`), um nível de
prioridade acima da do jogo: ela posiciona e lê (fileXio no console, stdio pelo `host:` do ps2link), dorme
enquanto o IOP trabalha e o jogo segue. Com a opção ligada toda leitura do disco passa por ela, inclusive a
antecipação de blocos em sequência. `ps2_cdrom_ler_dados` (carga do executável) continua esperando o resultado.
Medido na bancada (`host:`), cena de abertura do Crash 3, 18 s com a fala sendo buscada no disco: 2.449 das
36.000 amostras do perfil com o EE dormindo à espera do IOP (6,8% do tempo, um quadro de 50 ms ou mais a cada
busca); depois, 15 amostras e todos os quadros entre 30 e 37 ms. Crash 1, 1ª fase andando (52 s): 28 quadros de
50 ms ou mais antes, 1 depois.
**A bancada só tem `host:`** (o fileXio não é carregado quando o ELF vem do ps2link): com o pendrive a thread
chama `fileXioLseek`/`fileXioRead` no lugar de `fseek`/`fread`, o resto é o mesmo código. O primeiro teste
dessas duas chamadas dentro da thread é no console com pendrive.

**Som sem parar o jogo** (`ps2_spu_sem_espera = 1`, `ps1/spu.c`). Um pacote só vai para o IOP quando o anterior
voltou; com amostras (até 16 KB por pacote) o IOP leva uns 14 ms para devolver, e o pacote cheio seguinte
esperava esse tempo com o jogo parado (`kit_spu1_esperar`). Agora o pacote cheio vai para uma fila de até 8 e
sai sozinho, na mesma ordem (amostras antes do KON), assim que o IOP fica livre (`ps2_spu_bombear`, chamado a
cada conferência de interrupções). O acompanhamento das vozes (ENDX/ENVX) passou a contar, por pacote, as vozes
ligadas que ainda não saíram. Fila cheia: espera como antes.
Medido: abertura do Crash 3 (a fala é carregada aos pedaços), 61 esperas somando 854 ms em 162 s, cada uma um
quadro de 50 ms ou mais; com a fila, nenhuma. Nas telas de carregamento do Crash 1 eram 170 a 280 ms de espera
a cada 2 s.

**Salto por registrador dentro da região nativa por tabela** (linha `O tabela_saltos` na lista de rotinas,
`ps1/ferramentas/nativo.py`). O `jr`/`jalr` de dentro da região, e a volta de toda sub-rotina dela, ia por um
`switch (alvo)` com centenas de `case` espalhados, que o compilador resolve por busca binária. Agora vai por uma
tabela de rótulos indexada pelo endereço (`goto *`, extensão do GCC): uma conta, uma leitura e um salto. Os
destinos são os mesmos. Medido no Crash 3 debaixo d'água: o `switch` era 22% das amostras da região do desenho
(5,8% do quadro); com a tabela o tempo parado esperando o VBlank foi de 8,7% para 18,9% do quadro.

**Tabela de salto do código recompilado sem o laço de despacho** (`JR_LOCAL = True` no
`tools/jogo_transformar.py`, `ps1/ferramentas/transformar_gerado.py`). O `jr` por registrador que não é `$ra`
(o `switch` do jogo) saía sempre para o laço de despacho, que entrava de novo na mesma função pela entrada
"alias". Agora, se o destino é um bloco da MESMA função e está na tabela de despacho como entrada "alias", vira
`goto` direto, como o recompilador já faz para `j`; qualquer outro valor sai para o laço como antes. Além da
volta do laço em si, a função saía com `cpu->pc` diferente do endereço de retorno, então a chamada direta de
quem a chamou (V33, 0.54) se perdia e o `jr $ra` seguinte também ia pelo laço. Crash 3, fase do avião, 18 s:
1,21 milhão de voltas do laço com a 0.54, 391 mil com a 0.55 (1,56 milhão antes das duas). Convertidos: 153 `jr`
no Crash 3, 130 no Crash 2, 115 no Crash 1. Em quadros por segundo o ganho desta não sai do ruído.

**Para medir:**

- `ps2_gpu_trocas` / `ps2_gpu_troca_t` (`ps1/gpu.c`): quantas vezes o jogo trocou o quadro exibido (GP1 05h com
  outro endereço) e o relógio do PS1 da última troca. Medir a cadência olhando a tela de dentro do laço de
  despacho engana: com menos voltas do laço a troca só é vista alguns ms depois e aparecem pares de quadro
  "longo" e "curto" que não existem (foi o que o `medir.h` do Crash mostrou até hoje).
- `kit_spu1_espera_n` / `kit_spu1_espera_ciclos` (`src/som.c`): vezes e tempo em que o jogo ficou parado em
  `kit_spu1_esperar`.
- Perfil (`src/perfil.c`): linha nova `PERFIL: fora por zona: z=n ...`, que reparte as amostras de fora do
  código pelo valor de `kit_perfil_zona` na hora. Quase todas são o EE dormindo à espera do IOP; a camada `ps1/`
  marca as zonas 8 a 15 nas suas entradas (`PS2_ZONA` em `ps1/io.h`: escrita e leitura de E/S, BIOS, CD, som,
  VBlank). Foi assim que apareceu quem parava o jogo: zona do CD 1.625 amostras, escrita em E/S (o comando de
  leitura) 793, as outras quase nada.

## 0.54.0 — 23/12/2026 (chamada por ponteiro no código recompilado sem o laço de despacho)

- `ps1/ferramentas/transformar_gerado.py`: opção nova por jogo, `JALR_DIRETO = True` no `tools/jogo_transformar.py`.
  É o V33 para `jalr` com retorno em `$ra`: o alvo roda ali mesmo, na ordem do laço de despacho do port
  (`ps2_chamar_indireto`: o gancho `ps2_nat_fora` do jogo, se houver; região nativa; função recompilada). Se o alvo
  voltou para o endereço de retorno e nenhum código foi sobrescrito no meio (`g_cod_ver`), a função segue no bloco
  seguinte; qualquer outro caso (BIOS, interpretador, alvo que saiu por outro caminho) volta ao laço de despacho
  com `cpu->pc` como está, igual a antes. Sem a opção o código gerado não muda.
- Por quê (PS2 real, Crash 3, fase do avião, já com as regiões da 0.53): 1,56 milhão de voltas do laço de despacho
  em 18 s; 360 mil eram um `jalr` só (8001981C), com o retorno e o salto seguinte. Crash 3 tem 225 `jalr` no
  código recompilado, Crash 2 tem 157 e Crash 1 tem 108; todos viraram chamada direta.

## 0.53.0 — 23/12/2026 (regiões nativas: chamada direta para fora e entrada só por endereço conhecido)

Pedido do Guilherme no Crash Collection: "continua no máximo" (os três Crash a 30 quadros cravados). As duas
opções são linhas novas da lista de rotinas (`tools/nativas.txt`); sem elas o código gerado é o mesmo de antes.

- `O chamada_direta` (`ps1/ferramentas/nativo.py`): dentro de uma região (`R ...`), `jal` e `jalr` com retorno
  para um endereço de FORA da região deixam de sair para o laço de despacho do port. A região grava os
  registradores, chama o alvo ali mesmo (`ps2_nat_chamar`: o gancho do jogo `ps2_nat_fora`, se o port tiver;
  outra região; a função recompilada, por `psx_dispatch_game_compiled`) e, se o alvo voltou para o endereço de
  retorno, relê os registradores e continua. Qualquer outro caso (BIOS, código que só o interpretador roda, alvo
  que saiu por outro caminho, interrupção entregue no meio) devolve ao laço de despacho com `cpu->pc` como estava,
  igual a antes. O gravar/reler fica num bloco só por região (`L_CHAMA`).
  `ps2_nat_fora(cpu, alvo)` é opcional (símbolo fraco): o port define para código que não é do executável e que
  ele sabe rodar nativo (no Crash 2 e 3, o código em MIPS dos objetos das fases).
- `O saltos_conhecidos`: só se ENTRA numa região por endereço conhecido: as entradas da lista, o começo de cada
  faixa, o retorno de cada `jal`/`jalr` e os endereços das faixas que aparecem no executável como ponteiro
  (`alvos_indiretos`: palavra de dados alinhada, ou par `lui` + `addiu`/`ori`). Antes cada instrução da região era
  um `case` do `switch` de entrada, e por isso o compilador guardava todo registrador do PS1 na pilha a cada
  instrução (visto no código do EE: `sw`/`lw` na pilha em volta de cada conta). Salto por registrador para um
  endereço que não está no conjunto sai para o despacho, e o código gerado ou o interpretador fazem (resultado
  igual, só mais lento): linhas `E endereço,...` ou `E início:fim` (faixa inteira) acrescentam destinos que a
  procura não achou. Também entra sozinho no conjunto o endereço logo depois de todo desvio sem condição
  (`j`, `jr`, `b`): ali só se chega por salto (tabelas de `b alvo` com `jr` calculado, braços de `switch`).
  O que NÃO se acha sozinho: laço desenrolado em que se entra pelo meio (cópias do Crash 2 e 3): faixa `E`.
  Crash 3: `nativo.o` de cerca de 340 KB para 102 KB de código, 643 `case` em vez de mais de 9 mil; a compilação
  do Crash 2 caiu de 4 min 40 s para 1 min 46 s.
- `ps1/gte_regs.h`, `GTE_LISTA_K`: mais 10 comandos com função própria (DPCS, DPCT, DCPL, AVSZ3, AVSZ4 e cinco
  MVMVA), os que os três Crash usam e ainda iam pelo `gte_execute` genérico (5% do tempo na fase debaixo d'água
  do Crash 3, PS2 real). `transformar_gerado.py` passa a ler a lista do `gte_regs.h`, como o `nativo.py` (antes
  tinha uma cópia à mão que podia ficar para trás).
- `transformar_gerado.py` e `psyq_lista.py` pulam as linhas `O ...` e `E ...` da lista.
- Por quê (medido no PS2 real com o `medir.elf` do Crash Collection): Crash 3, 1ª fase: 1,84 milhão de voltas do
  laço de despacho em 15 s, quase todas entre uma região e rotinas vizinhas que tinham ficado fora dela. Crash 2,
  fase do rio: 1,43 milhão. A lição vale para todo port: a região tem de cobrir as rotinas que ela chama o tempo
  todo, e o que sobrar de chamada para fora vai direto.

## 0.52.0 — 23/12/2026 (revisão geral: teste único do criador, acessos sorteados ao hardware, conferência da cópia)

Pedido do Guilherme: revisão geral do kit e do estudo. Relatório: `_ESTUDO/estudos/revisao-geral-2026-12-23.md`.

- `ferramentas/criador/testar_jogo.js` (novo): o teste da parte do jogo no criador, igual para todo port de PS1. Lê o
  `criador.json` e o `jogo.js` do port; com os arquivos do disco confere o jogo de verdade. Antes cada port tinha uma
  cópia do teste do Tekken 3, e a dos três Crash falhava no `make test` (conferia o disco do Tekken). O modelo de port
  novo já roda esse teste. `T1 = 0` no `jogo.js` quer dizer "qualquer cópia" (vale o SYSTEM.CNF, não o tamanho).
- `ps1/testes/fuzz_io.c` (novo, no `make test` do modelo): leituras e escritas sorteadas nos registradores do PS1,
  comandos de GPU e DMA, com ASan e UBSan. 160 milhões de acessos em 8 sementes sem erro de memória nem laço sem fim.
- `ferramentas/sincronizar.sh --conferir`: quando só os textos da raiz (CHANGELOG, ERROS, README) da base são mais
  novos, avisa e passa. Antes uma anotação no ERROS.md derrubava o `check.sh` de todos os ports até sincronizar.
- Compilação com `-Wall -Wextra -Wshadow` em todos os arquivos do kit (gcc do EE, pelos comandos do Tekken 3 e do
  SOTN): três avisos corrigidos (`ps1/gpu.c`, `ps1/cdrom.c`: variável local com o nome de outra; `comum/gs_render.c`:
  formato do printf). O código gerado não muda.
- Medidas no PS2 real (Crash 2, kit 0.51) no relatório: onde o tempo vai e o que foi tentado.

## 0.51.0 — 21/12/2026 (página de 4 bits ocupa meia fatia do cache de texturas)

- `comum/cache_paginas.h` (novo, só a conta) e `comum/gs_render.c`: a página de 4 bits usa 32 KB do cache do GS em
  vez de 64 KB; a de 8 bits continua com 64 KB. A busca de uma página da VRAM é direta (antes varria o cache). O
  vetor do cache tem o mesmo tamanho em bytes, para não mudar o lugar dos dados quentes (`quente.h`).
- Medido no PS2 real, Crash 2 em 480p (17 fatias): de cerca de 11 páginas reenviadas por quadro para menos de 1 a
  cada 40 quadros, na demonstração de 158 a 180 s.
- Teste no PC: `ps1/testes/cache_paginas_test.c` (sorteio contra uma memória do GS imitada, seis tamanhos de cache).

## 0.50.0 — 21/12/2026 (textura vai para o GS com uma cópia a menos)

- `comum/gs_render.c`: a página de 4/8 bits que falta no cache vai direto da sombra da VRAM para a fila; antes
  passava por um buffer no meio. Só a página que passa da borda da VRAM ainda usa o buffer. A imagem é a mesma.
- Medido no PS2 real, Crash 2, demonstração de 158 a 180 s: as cópias de textura caíram de 2,6 s para 1,2 s em
  22 s de jogo. Quadros de 160 a 180 s: 392 e 400 antes, 416 depois.
- O mesmo perfil: a LIBGPU recompilada inteira (DrawOTag, LoadImage, PutDrawEnv...) gasta 0,12% do EE, então não
  ganha versão nativa. O que sobra é o cache de texturas: 24 páginas diferentes na fase, cerca de 11 reenviadas por
  quadro, nenhuma por mudança de conteúdo (falta lugar). Ideia ainda não feita: página de 4 bits ocupar meia fatia.

## 0.49.1 — 21/12/2026 (aviso falso das funções de GPU)

- `ps1/bios_hle.c`: A0:48 a A0:4C (GPU) são tratadas e mesmo assim apareciam no aviso da 0.49.0; agora saem antes
  dele. Achado no primeiro teste do aviso no PS2 real, com o Crash 2.

## 0.49.0 — 21/12/2026 (o log diz qual função da BIOS falta)

- `ps1/bios_hle.c`: função das tabelas A0/B0/C0 que o kit não trata continua devolvendo 0, mas no ELF de
  diagnóstico (`PORT_DIAG`, ou `-DKIT_BIOS_AVISO` em qualquer port) aparece uma vez no log:
  `BIOS: B0:5B sem tratamento, devolve 0 (ra=...)`. No ELF normal nada é compilado. Teste em `revisao_bios_test`.

## 0.48.2 — 21/12/2026 (mais 11 funções da LIBGPU conferidas)

- `ps1/ferramentas/psyq_lista.py`: segundo corpo conferido de SetSprt, SetSprt16, SetTile1/8/16, SetLineF2/G2,
  SetLineF3/G3 e SetLineF4/G4 (SDK 4.0 em diante: Tekken 3 e Crash 2). As nativas do `psyq.c` são as mesmas;
  `psyq_test` com 400 sorteios cada, sem diferença. Os nomes vieram do banco do RecompOne junto ao rg_psyq
  (`relatorios/<jogo>_unido.csv`). ClearOTag do Crash 1/2 e GetTPage do Crash 1 têm outro corpo e ficam de fora.

## 0.48.1 (ramo largo-16x9, em teste) — 21/12/2026 (revisão)

- `pcrtc_display`: a posição não leva o começo da imagem para antes de 0 (o valor negativo sujava os outros
  campos do registrador); nos tamanhos usados nada muda.
- `gsr_gs_mais_novo` e a marcação: um retângulo que passa da borda da VRAM vai até a borda (antes, o fim dava a
  volta e o laço não olhava nada).

## 0.48.0 (ramo largo-16x9, em teste) — 21/12/2026 (a conta do PCRTC num lugar só)

- `comum/pcrtc.h` (novo, só cabeçalho, sem gsKit nem libgraph): `pcrtc_display(...)` dá o valor do registrador
  DISPLAY do PCRTC com os números testados no console (480p a partir de 232/35, NTSC de 652/26 subindo o que
  passa de 224 linhas, 480i com o quadro de 240 linhas a partir da linha 50 com MAGV 1, 480p com o quadro de 240
  linhas). `tela_gs.c` usa ela; o port do Yu-Gi-Oh, que liga o PCRTC direto na VRAM do GS, também. Conferido
  com as contas antigas das duas (0 diferenças em todos os tamanhos e posições usados).

## 0.47.0 (ramo largo-16x9, em teste) — 21/12/2026 (leitura de volta do GS, vinda do port do Yu-Gi-Oh)

- `comum/gs_render.c`: `gsr_ler(bytes, fbw, x, y, w, h, saida)` / `gsr_ler_vram(...)` trazem pixels de 16 bits do
  GS para a RAM (VIF1 virado ao contrário, a mesma leitura do Yu-Gi-Oh desde a v0.1, testada no PS2 real); o que
  está na fila e o envio adiado vão antes. `gsr_gs_mais_novo(x, y, w, h)`: o GS desenhou ali (desenho,
  preenchimento ou cópia) depois da última cópia da CPU (`gsr_enviar`), por bloco de 64 x 32: a sombra da CPU
  está velha. No PCSX2 a leitura do autoteste do Yu-Gi-Oh saiu igual byte a byte à antiga.

## 0.46.0 (ramo largo-16x9, em teste) — 21/12/2026 (o que o Yu-Gi-Oh precisa para desenhar com o kit)

- `comum/gs_render.c`: `-DGSR_FILA_QW=n` escolhe o tamanho da fila (padrão 32768 qwords = 1 MB nos 2
  buffers; o Yu-Gi-Oh usa 8192 = 256 KB, tem pouca RAM livre).
- `gsr_init` pode ser chamado de novo: esquece os bancos e o 16:9 largo e devolve as fatias ao cache (o
  Yu-Gi-Oh refaz o GS depois da abertura).
- `gsr_largo_imagem(x, y, w, h, &fbp, &fbw, &margem)`: onde está a imagem larga de uma área de desenho, para o
  port que liga o PCRTC direto nela (sem `gsr_exibir_em`). Pinta os lados de preto quando nada foi desenhado
  nela desde a última vez, como o `gsr_exibir_em`.

## 0.45.0 (ramo largo-16x9, em teste) — 21/12/2026 (bancos de textura, vindos do port do Yu-Gi-Oh)

- `comum/gs_render.c`: `gsr_bancos_reservar()` + `gsr_banco(id, pixels, geracao)`. Um banco é uma "VRAM"
  extra (1024 x 512, 16 bits) na RAM do port, que os desenhos seguintes leem no lugar da VRAM do PS1 (no
  Yu-Gi-Oh: letras da tradução, modelos do campo, mods). Páginas de 4/8 bits usam o cache de índices (a fatia
  guarda o banco) e a CLUT do próprio banco; 15 bits sobem a página inteira para uma área reservada. A memória
  são 3 fatias do fim do cache. Primeiro passo para o Yu-Gi-Oh desenhar com o kit. Sem chamar as funções,
  nada muda (Tekken 3 compila com 0 avisos).

## 0.44.0 (ramo largo-16x9, em teste) — 21/12/2026 (16:9 largo de verdade, vindo do port do Yu-Gi-Oh)

- `comum/gs_render.c`: `gsr_largo(1)` cria, para cada área de desenho do tamanho de uma tela (256..640 x
  192..512), uma imagem larga com 1/6 da largura a mais de cada lado. Polígonos e linhas são desenhados de novo
  nela até as bordas; sprites ficam no corte do 4:3 (menos os de cor sólida da largura toda: fades, limpezas);
  preenchimentos, cópias e envios da CPU na área são espelhados no centro. A VRAM do PS1 não muda.
  A memória sai das últimas fatias do cache de texturas (até 16, deixando 8): 2 imagens quando cabem, senão 1.
- `gsr_exibir_em`: a imagem larga vai por cima, nas linhas da área de desenho, na largura toda do buffer (no
  lugar das faixas pretas). A área de desenho pode ser menor que a exibida (Tekken 3: desenha 0,20-367,467 e
  mostra 0,0-367,479).
- `ps1/video_gs.c`: com `-DKIT_LARGO` no Makefile do port, o 16:9 do AJUSTES (480p) vira o largo. Sem a
  opção nada muda.
- PS2 real (Tekken 3, 480p 16:9): o chão vai até as bordas; o cenário do fundo para no 4:3, porque o jogo não
  desenha além (descarta antes de mandar para a GPU). Sem `KIT_LARGO`, igual ao de antes.

## 0.43.0 — 21/12/2026 (camada Psy-Q: LIBGTE de matrizes e LIBGPU de primitivas)

- `ps1/psyq.c`: +47 funções. LIBGTE: `MulMatrix0/MulMatrix/MulMatrix2`, `ApplyMatrix`, `ApplyRotMatrix`,
  `RotTrans`, `NormalClip`, `ScaleMatrix`, `TransMatrix`, `TransposeMatrix`, `SetLightMatrix`,
  `SetColorMatrix`, `SetBackColor`, `SetFarColor`, `ReadLightMatrix` (mesma ordem de acesso à GTE da
  original). LIBGPU sem hardware: `GetTPage`, `GetClut`, `NextPrim`, `IsEndPrim`, `AddPrim`, `AddPrims`,
  `CatPrim`, `TermPrim`, `SetSemiTrans`, `SetShadeTex`, `SetPoly*`, `SetSprt*`, `SetTile*`, `SetLine*` e
  `ClearOTag` (endereços do jogo lidos das instruções da própria função; nível de depuração >= 2 ou n = 0
  ficam com a recompilada).
- `transformar_gerado.py`: a chamada põe o endereço da função em `ps2_psyq_ende` antes de chamar a nativa.
- `psyq_lista.py --descobrir`: liga todos os nomes do kit com o hash do corpo em comentário, para o
  `psyq_test` conferir uma versão nova da biblioteca antes de o hash entrar em `CORPOS`.
- `psyq_test.c`: o interpretador ganhou lh/lhu/sh, mult/multu/mfhi/mflo, xor/nor, slti/sltiu, sllv/srlv.
  Tekken 3: 45 funções; Crash 1: 41; Crash 2: 30; Crash 3: 16; todas iguais às originais (400 sorteios).
- Ficam de fora de propósito: `ClearOTagR`, `DrawOTag`, `LoadImage`, `DrawSync` e a LIBSPU. Elas só
  programam o DMA/GPU/SPU, que já são C do kit (dma, gpu.c, spu.c); uma cópia nativa não ganharia
  quase nada e o `psyq_test` não confere escrita em registrador de hardware.

## 0.42.0 — 21/12/2026 (camada Psy-Q nativa nos ports de recompilação: modelo da Mega Man X Collection)

- `ps1/psyq.c`: funções da Psy-Q em C do kit, por nome, as mesmas para todos os jogos: `SetRotMatrix`,
  `SetTransMatrix`, `SetGeomOffset`, `RotTransPers` (LIBGTE; Tekken 3 e Crash 1/2/3) e `memset`, `bzero`,
  `memcpy`, `strlen`, `strcpy`, `strcmp`, `strncmp` (LIBC2; Tekken 3 — nos Crash a LIBC.LIB só chama a BIOS,
  que já é nativa no `bios_hle.c`). Memória pelo mesmo caminho do código recompilado (com a marcação de
  código sujo); memset/memcpy em bloco quando a faixa está toda na RAM.
- `ps1/ferramentas/psyq_lista.py`: escreve o `tools/psyq.txt` do port a partir do relatório do rg_psyq; só liga
  a função cujo corpo (até o `jr ra`) tem um hash já conferido (outra versão da biblioteca fica de fora).
- `transformar_gerado.py`: com `tools/psyq.txt`, a função recompilada chama `ps2_psyq_<nome>` na entrada
  normal (como as rotinas de `nativas.txt`; endereço nas duas listas para o build).
- `ps1/testes/psyq_test.c` (no `make test` dos ports): roda a função ORIGINAL do disco num interpretador MIPS
  pequeno e a nativa com as mesmas entradas sorteadas (400 por função: ponteiros nulos, scratchpad, KUSEG,
  sobreposição, tamanhos <= 0, caracteres com sinal); confere a RAM inteira, o scratchpad, os 64
  registradores da GTE e os registradores da CPU. Iguais nos 4 jogos.

## 0.41.0 — 21/12/2026 (ferramentas e testes dos ports de recompilação no kit)

- `ps1/ferramentas/transformar_gerado.py`: um motor só para Tekken 3 e Crash 1/2/3 (antes 4 cópias que
  divergiam). O que é do jogo fica em `tools/jogo_transformar.py` do port: `EXE`, `VWAIT` (V48), `V55`,
  `PILHA_DIRETA` (V56), `R0_ZERO` (V63) e os ganchos `antes_r0(s)` (V62 do Crash 2) e `fim(s)` (V65 dos
  Crash 2 e 3). Uso: `transformar_gerado.py <entrada> <saída> <pasta tools do port>`. Conferido: as 125
  saídas (build/r) dos 4 jogos são iguais byte a byte às do script antigo de cada port.
- `ps1/ferramentas/nativo.py`: a versão mais nova (V70 do Crash 2/3: overlays de despejo, div/divu,
  lwl/lwr/swl/swr, regiões). Num `.bin` o executável sai do BOOT do SYSTEM.CNF (antes TEKKEN3\SLUS_004.02
  fixo). Saída igual à antiga no Crash 2/3 e no Tekken 3; no Tekken 3 e no Crash 1 ganha 2 includes e o
  `ps2_nat_regiao` vazio (não usado).
- `ps1/ferramentas/msx_fonte.py` e `ps1/testes/`: os 16 testes de PC iguais nos 4 ports (ram, memory, gpu,
  gte, mdec, revisão, cd, som com `JOGO_CDDA_NOMES`, cartão...) + `stubs_pc.c`. Nos ports fica só
  `tests/telas_test.c` (telas de cada jogo).
- Ports e modelo: Makefile aponta para `$(KIT_PS1)/ferramentas` e `$(KIT_PS1)/testes`; apagadas as cópias
  e, nos Crash e no modelo, as ferramentas que eram do Tekken 3 (extrair_exe, artes do OPL, rodar_pcsx2,
  rodar_ps2_rede, gerar_e_compilar_ee) e o atalho `tools/comprimir_elf.sh`. `preencher_modelo.py --sem-v56`
  escreve `PILHA_DIRETA = False` no `jogo_transformar.py`.

## 0.40.0 — 21/12/2026 (`kit/comum/tela_gs.c`: a tela do PS2 igual em todos os ports de PS1)

- Novo `comum/tela_gs.c/.h` (MIT): DMA do GS e VBlank, modos (480i, 240p, 480p, 16:9, o 480i com o quadro
  do 240p da bancada), posição na TV, a memória do GS para a VRAM do PS1 e o cache do gs_render, a cópia
  da VRAM para a textura (15 e 24 bits, com a sombra da ps1/ quando houver) e o sprite que estica a imagem.
  `ps1/video_gs.c` e `psyz/ps2_tela.c` incluem esse arquivo (Makefiles e CMake dos ports não mudam) e só
  guardam o que é de cada camada: na ps1/ os 2 buffers com a troca no VBlank, o controle e a sombra; na
  psyz/ a API `Ps2Tela_*` e as threads acordadas no VBlank. O jeito de cada uma vem em `TelaGsJeito`
  (ps1/: 2 buffers de 16 bits, 480 linhas no 480i; psyz/: 1 buffer de 32 bits, 448 linhas nas telas).
- Iguais agora nas duas camadas: a amostra fora da escala inteira começa em 1/8 de texel (era só na ps1/);
  CT24 com linhas múltiplas de 8 e a sombra (era só na ps1/); a textura só com a largura usada (a ps1/
  mandava sempre 640 de largura); as telas do kit (abertura) em 32 bits quando cabem (eram 15 bits na ps1/);
  a posição da tela AJUSTES também na psyz/.
- `comum/gs_render.c`: a exibição com a textura começando na página da área exibida (0.33.0) só na ps1/
  (`GSR_EXIBIR_PAGINA`). No SOTN o PS2 real mostra certo, mas o PCSX2 mostrava só uma barra na tela do
  título. O commit do SOTN com o kit 0.39 (c067dd8) tinha esse defeito no PCSX2: o teste dele saiu de
  objetos velhos do build (sobra de um `git stash`). Para o SOTN, depois de mexer no `kit/`, tocar os
  arquivos (`find kit -name '*.[ch]' -exec touch {} +`) antes de compilar.
- Testado no PS2 real e no PCSX2: Tekken 3, Crash 1/2/3 e SOTN.

## 0.39.0 — 21/12/2026 (`kit/comum/`: o hardware do PS1 igual em todos os ports)
Pedido do Guilherme: todo jogo de PS1 usa o mesmo hardware, então a camada tem que ser a mesma em todos os
ports (como a Capcom na Mega Man X Collection: uma camada Psy-Q no ELF, cada jogo um módulo). Estudo:
`_ESTUDO/estudos/base-comum-ports-ps1-2026-12-21.md`.
- **`comum/gs_render.c/.h` (MIT)**: uma GPU do PS1 no GS só. Base: `ps1/gs_render.c` 0.38 (scratchpad,
  envio adiado do MDEC, VRAM que dá a volta, vértice sem limite, `sync.l "memory"`). Do SOTN entra o meio
  texel nos quadriláteros "de sprite" (`meio_texel_quad`; faixas pretas no Drácula no PS2 real), agora em
  todos os ports. Sai da cópia do SOTN o painel de texto e os contadores (ninguém usava). `quente.h` só
  quando existe no include path (recomp); na PsyZ as variáveis ficam no `.bss` como antes.
- **`comum/cartao_ps1.c/.h` (MIT)**: um memory card do PS1 só. `CARTAO_PS1_LIVRE` (ligado em `psyz/`) = regra
  da libmcrd (qualquer tamanho, modo do open); sem ele (recomp) = regra da BIOS (quadros de 128). Soma sem
  estouro (V61) nos dois.
- `ps1/` e `psyz/` guardam arquivos de mesmo nome que só incluem os de `comum/`: Makefiles e CMake dos ports
  não mudam. `psyz/ps2_tela.c` chama `gsr_exibir_em` (mesma ordem de parâmetros da cópia antiga do SOTN).
- Testado antes de entrar no main (ramo `unificado`, cópias em /tmp): Tekken 3 (0.32 → 0.39) e Crash 2 (0.34 → 0.39)
  no PCSX2 e no PS2 real da bancada (luta/fase em 3D aos 200 s, igual aos ports atuais); `psyz/` compilado com
  as flags do SOTN sem avisos. Fotos: `_ESTUDO/estudos/teste-kit-unificado-2026-12-21/`.
- `comum/gs_render.c`: a parte do autoteste que usa a GPU emulada (`ps2_gpu_gp0_bloco`) só entra com `GSR_COM_GPU_PS1` (ligado pelo `ps1/gs_render.c`). Sem isso o SOTN (psyz/) não linkava.
- `comum/gs_render.c`: o vértice sem limite (`xyz_vert`, rápido) só na camada ps1/, onde a GPU já corta em 11 bits; no psyz/ os vértices vêm em int da API e passam pelo limite de 0..4095, como antes. (Corrigido na 0.40.0: não era isso que fazia a barra no título do SOTN; o teste usou objetos velhos do build.)

## 0.38.0 — 20/12/2026 (código vizinho de variável não cai mais no interpretador)
- `ps1/codigo.c` (`trecho_original`): num grânulo de 64 bytes sujo, só o pedaço do trecho pedido decide se o
  código compilado vale. Antes o grânulo inteiro era comparado: uma variável escrita no mesmo grânulo deixava
  o código vizinho "mudado" para sempre. No Crash 3 o handler do root counter 2 (0x8003AE70, logo antes do
  relógio 0x8003AE8C) rodava no interpretador ~1000 vezes por segundo (perfil da história, PS2 real).
- `ps1/io.c`: `ps2_perfil_gpu_ciclos` soma o tempo das listas da GPU (perfil do ELF de diagnóstico).

## 0.37.0 — 20/12/2026 (vídeos do MDEC a 15 quadros/s no PS2 real: abertura do Yu-Gi-Oh sem engasgo)
O Guilherme viu a abertura do Yu-Gi-Oh FM (port feito pelo gerador) engasgando; a 0.3.3 beta (decomp) não engasga.
Medido com o ELF de diagnóstico: ~11–13 quadros/s no PCSX2 e no PS2 real (o vídeo é de 15), igual no kit
antigo (não foi a 0.36.0). No PS2 real o kit gastava ~45% do tempo do vídeo: IDCT 15%, cor 9%, envio das faixas
ao GS 9%, conversão de 24 bits 6%. Com tudo abaixo: **15 quadros/s** (13,5–15,5) no PS2 real e no PCSX2, o
vídeo acaba no tempo certo.
- **`ps1/mdec.c`**: IDCT com as instruções de 128 bits do EE (MMI, `idct_linha_mmi`): PMADDH soma v*E[z][x] nas
  8 saídas de uma vez; mesmas somas de 32 bits e o mesmo arredondamento do C (igual bit a bit). Só com
  `-DKIT_MDEC_MMI` (o modelo `port_ps1_recomp` liga); quando a tabela chega, `idct_conferir_mmi` compara com o C
  em 64 blocos de teste e, se algo diferir, fica o C. No PS2 real o IDCT caiu de ~300 para ~135 ms a cada 2 s.
  Caminho em C também mais leve quando a tabela é a do PS1 (`idct_rapida`: soma e diferença das saídas x e 7-x,
  4 ou 5 multiplicações por coeficiente em vez de 8, mantendo o pulo dos zeros), conferido igual bit a bit
  contra o kit 0.36.0 em 40 mil macroblocos aleatórios no PC (os testes do MDEC dos ports não mudam).
- **`ps1/video_gs.c`**: no modo de 24 bits a imagem vai ao GS como textura **PSMCT24** (o formato da VRAM do
  PS1 nesse modo): um memcpy por linha em vez de converter cada pixel para 15 bits, e o vídeo sai com as cores
  de 24 bits. A cópia agora é feita quando o jogo troca o quadro exibido (GP1 05h) ou, sem troca, quando a VRAM
  mudou (a cada 3 VBlanks); antes era a cada 3 VBlanks fixos (quadros de 3 e de 6 VBlanks num vídeo de 15/s).
  Se a textura de 24 bits não couber (mais de ~640x340), fica a conversão de antes.
- **`ps1/gs_render.c/.h`**, **`ps1/gpu.c`**: `gsr_enviar_adiado`. Com a exibição em 24 bits, as faixas que o jogo
  manda para a VRAM (LoadImage) só juntam um retângulo; ele vai ao GS de uma vez antes do próximo comando ao GS
  (`reservar`), em vez de uma cópia para a fila e um envio por faixa.
- **`modelos/port_ps1_recomp/Makefile`**: `-DKIT_MDEC_MMI`; a conferência `build/mult1_ok` aceita o multiplicador 1
  em `gte.o` e `mdec.o` (o PMADDH escreve HI/LO inteiros; os dois trechos são asm fechados). Tekken 3 e Crash
  continuam no C até ligarem as duas coisas no Makefile deles.
- Testado com o port de teste do Yu-Gi-Oh FM: 0 avisos, `make test` ok; **PCSX2**: 15 quadros/s, vídeo com as
  cores certas; **PS2 real** (bancada): 15 quadros/s no ELF de diagnóstico, o MMI passou na conferência.

## 0.36.0 — 19/12/2026 (port novo de PS1 já com as telas novas do Yu-Gi-Oh: tema do jogo, trapaças, resolução)
Regra do Guilherme: ports novos usam SEMPRE as telas novas, as do port do Yu-Gi-Oh FM (a ideia do Super Mario
World: as telas com a arte, a fonte e as caixas do próprio jogo); as telas antigas (V62 do Tekken) saem do modelo.
- **`modelos/port_ps1_recomp/runtime/`**: saíram o `telas.c`/`telas.h` antigos (abertura, erro e lista de
  trapaças do kit, sem vídeo nem tema). Entraram, copiados sem mudança de `Yu-Gi-Oh! Forbidden Memories/Codigo/
  src/ps2/`: `ajustes.c/.h` (AJUSTES com vídeo, tela, idioma, posição e trapaças; "a imagem apareceu?"; lista de
  trapaças; título; apoio; carregando), `tema_disco.c/.h` (a arte lida do disco do jogador), `trapacas.c/.h` e
  `intro_qr.h`. O `telas.c` novo liga essas telas ao port recompilado com a lógica do `platform_ps2.c` do
  Yu-Gi-Oh (AJUSTES.TXT ao lado do ELF ou no memory card na ISO, contagem de 5 s, confirmação do modo novo,
  TRAPACAS.TXT/.LIG, L2+R2+X troca 4:3/16:9 no jogo). `telas_erro.c`: a tela "Jogo não encontrado" do kit.
  `traducao.c`: gancho da tradução (sem ela a linha Idioma fica em English, como no Yu-Gi-Oh sem o pt-br.txt).
  `kit_trapacas.o` fora do link (os nomes são os mesmos do `trapacas.c` do Yu-Gi-Oh).
- **`ps1/video_gs.c/.h`**: modos de vídeo para a tela AJUSTES: `ps2_video_init_telas`, `ps2_video_abrir_modo`
  (480i, 240p, 480p; 16:9 com faixas pretas só no 480p), `ps2_video_iniciar_desenho`, `ps2_video_larga`,
  `ps2_video_posicao` (posição na TV, também ao vivo no 480i pelo gsKit). PCRTC do 240p/480p com os números do
  Yu-Gi-Oh (os mesmos de `psyz/ps2_tela.c`). `ps2_video_init()` continua igual (Tekken e Crash não mudam).
- **`ps1/gs_render.c/.h`**: `gsr_exibir_em` (a imagem a partir de uma coluna, para o 16:9); `gsr_exibir` igual.
- **`kit/abertura.h`**: `KitAbertura.so_vinheta` = só a vinheta (o port desenha título e apoio com as telas dele).
- **`novo_port_ps1.sh`**: avisa que as telas vêm com a arte do Yu-Gi-Oh e que, num jogo novo, `tema_disco.c` e os
  textos do `ajustes.c` são trocados pelos do jogo (ROTEIRO, "Telas e tema do jogo").
- Testado com o port de teste do Yu-Gi-Oh FM (em /tmp): 0 avisos, `make test` ok; **PCSX2**: vinheta, AJUSTES com
  a moldura de pedra, as cartas e a fonte do jogo; jogo em 480p 16:9 e em 240p; **PS2 real**: 480p 16:9 na tela
  título e a tela AJUSTES.

## 0.35.1 — 19/12/2026 (ROM da BIOS do PS1 no mapa: o Yu-Gi-Oh FM chega à tela título)
- **`ps1/memory.c`**: leitura na ROM da BIOS do PS1 (0x1FC00000–0x1FC7FFFF, KUSEG/KSEG0/KSEG1) não para mais o
  jogo: devolve o texto da versão em 0x7FF32 ("System ROM Version 4.1 12/16/97 ") com a letra da região em
  0x7FF52 (`PS1_BIOS_REGIAO`, padrão `'A'`), e 0 no resto. Acesso fora do mapa agora escreve
  "MEM: acesso fora do mapa (...) em xxxxxxxx" antes do `abort()` (no ELF de diagnóstico vai para o log).
- Achado com o port de teste do Yu-Gi-Oh FM feito pelo `novo_port_ps1.sh`: ~2 s depois de iniciar o som o jogo lia
  0xBFC7FF52 (região) e voltava ao navegador do PS2. Com a correção, no **PCSX2**: tela título ("PUSH START
  BUTTON") em ~57 quadros/s, 90 s sem parar; **PS2 real** (bancada, 75 s): tela título também. Tekken 3 e Crash não leem a ROM (não mudam).
- `ROTEIRO.md`: sintoma "MEM: acesso fora do mapa" e o ELF de diagnóstico com `--wrap=exit`.

## 0.35.0 — 19/12/2026 (port novo de PS1 num comando)
Pedido do Guilherme: "com todo nosso estudo, deixar pronto para fazer os ports de PS1 o mais rápido".
- **`ferramentas/novo_port_ps1/novo_port_ps1.sh`**: o `portar_crash.sh` da Crash Collection generalizado
  para qualquer jogo (`--id`, `--nome`, `--imagem`; etapas checar, preparar, gerar, ps2, compilar, testar;
  `--etapa`/`--so` para refazer; a ficha fica em `<port>/novo_port.env`). Cria `Playstation 1/<nome>/Codigo`
  (git + aviso do MURAL + 1º commit), a cópia do kit, o C gerado e o pacote em `ELF OU ISO TESTE/APPS/<ID>`.
  `ler_disco.py`: EXE pelo SYSTEM.CNF (também dentro de pasta), faixas de áudio, setores e CRC32 para o criador.
  `preencher_modelo.py`: acha o v_wait e o VBlank da libpad pelos bytes dos do Tekken 3 (a carga do EXE
  vem do cabeçalho, não fixa) e preenche os marcadores. O teste roda o `rgforge pc` com 75 s.
- **`modelos/port_ps1_recomp/`**: o projeto PS2 de um port recompilado com marcadores (`@EXE@ @UP@ @LO@ @NOME@
  @TELA@ @PADVB@ @VWAIT@ @T1@…`). Saiu do Crash 1 com o `nativo.py` (LWL/LWR, regiões `R`) e o
  `transformar_gerado.py` (V63, regiões V67) do Crash 3; sem o V65 e o perfil do v_wait (só do Crash 3), sem o
  teste do criador e a página antiga do Tekken. `CRASH_DIAG` virou `PORT_DIAG`. CD-DA só quando o disco tem a
  faixa de áudio em arquivo à parte. `tests/som_test.c`: o teste do CD-DA só roda com `JOGO_CDDA_NOMES` (sem
  isso o `make test` parava em `assert(cdda_arq)`; nos Crash, que vieram do mesmo arquivo, também para).
- **`ferramentas/novo_port_ps1/ROTEIRO.md`**: do disco aos 60 quadros (sintoma → causa → o que fazer).
- **`ferramentas/sincronizar.sh`**: `modelos/` não vai para a cópia dos ports (nem conta como mudança).
- Testado no **PC** com o Yu-Gi-Oh FM (SLUS_014.11, em /tmp): disco → ELF em ~6 min, 0 avisos do gcc,
  ELF de 21,5 MB carregado, `make test` passa; no PCSX2 a abertura do kit roda e depois o jogo volta ao navegador do PS2.
  Achado: o veredito "TELA: PASSA" do `rgforge pc` também passa com o navegador e com a tela Apoie
  (os PASSA dos Crash em 18/12 eram a tela Apoie): olhar a foto.

## 0.34.0 — 19/12/2026 (camada psyz/: o backend PS2 da PsyZ, vindo do SOTN)
Pedido do Guilherme depois do guia da "HAL da Psy-Q" (`_ESTUDO/estudos/guia-hal-psyq-ps2-2026-12-19.md`).
- **`psyz/` (nova, MIT):** a parte genérica do backend PS2 da PsyZ que estava em `ps2/psyz_ps2/` do SOTN:
  `ps2_gpu.c` + `gs_render.c/.h` (desenho no GS), `ps2_tela.c`, `ps2_os.c`, `ps2_som.c`, `ps2_spu2.c`, `ps2_xa.c`,
  `ps2_filme.c`, `ps2_iso.c`, `ps2_modulos.c/.h`, `ps2_resto.c`, `cartao_ps1.c/.h`. As declarações viraram
  `psyz/psyz_ps2.h`; o que só o jogo tem (telas, trapaças, memory card, tradução, vigia) o jogo declara no
  `jogo_psyz.h`, que o `psyz_ps2.h` inclui no fim. Contrato e ganchos em `psyz/README.md`.
  Mudança no código: só os `#include` (`ps2_interno.h` → `psyz_ps2.h`; os dois headers da tradução do SOTN
  saíram do `ps2_gpu.c` e foram para o `jogo_psyz.h` do SOTN) e o SPDX MIT em `gs_render` e `cartao_ps1`.
- **`ferramentas/sincronizar.sh`:** mudança sem commit numa camada que o port não leva (`ps1/` com
  `--sem-ps1`, `snes/` com `--sem-snes`) não marca mais `+mudanças` na ORIGEM desse port.
- Conferido no **PC**: o SOTN compilado com `kit/psyz` tem as mesmas funções, do mesmo tamanho, que o de
  antes (nm; só a string da versão mudou); `ps2/testes/iso_teste.sh` (296 arquivos iguais) e
  `cartao_teste.sh` passam. Ports que não usam a camada (Tekken 3, Crash, RnRR, Digimon) só ganham a pasta
  na próxima sincronização.

## 0.33.0 — 19/12/2026 (tela sem rasgo: dois buffers, troca no VBlank real)
Achado no port do Crash 3 (o cliente filmou a TV tremendo no meio da tela na abertura), testado no **PS2** real.
- **`ps1/video_gs.c`**: havia um buffer de tela só, e a cópia da VRAM do PS1 para ele saía no VBlank *emulado*
  (qualquer altura do feixe da TV): metade da imagem nova e metade da velha, um rasgo andando no meio da tela.
  Agora são dois buffers de 16 bits (o mesmo espaço do buffer de 32 bits de antes; o PS1 tem 15 bits de cor):
  desenha no que não está na TV e a troca (DISPFB2) é feita na interrupção do VBlank real do PS2.
  Gravação da captura a 60 quadros: nenhum quadro com só uma parte da tela mudada.
- **Tela com 480 linhas** (eram 448): a imagem de 240 linhas do PS1 sai com cada linha em exatamente 2
  linhas da TV, os dois campos do entrelaçado ficam iguais. Com 448 (escala 1,87) algumas linhas do PS1
  caíam numa linha só da TV, apareciam num campo e não no outro: as bordas tremiam (visto na filmagem
  da abertura do Crash 3). 480i do PS1 sai 1:1; altura menor fica no alto com o resto preto.
  `ps2_video_mostrar_rgb` também desenha no buffer de trás e troca no VBlank.
- **`ps1/gs_render.c` (`gsr_exibir`): lado direito tremendo.** A cópia da VRAM do PS1 para a tela era um
  sprite da largura toda; com 512 -> 640 o GS acumula o erro do passo de U ao longo da linha e, no terço
  direito, a amostra trocava de texel conforme o buffer do jogo (x=0 ou x=512): colunas pulando a cada
  quadro (medido na captura, sala dos portais do Crash 3 parada). Agora em colunas de 32 pixels com o U de
  cada uma calculado exato, e fora da escala inteira a amostra começa em 1/8 de texel.
- `gsr_exibir`: com a área exibida começando em página inteira (64x64), a textura começa nela (TBP0
  deslocado) e U/V saem de 0: os dois buffers do jogo dão as mesmas amostras, inclusive a última coluna.
- Sem esperar o GS a cada VBlank: a cópia vai na fila e vira troca pendente no VBlank seguinte (com o DMA
  do GIF parado). A espera segurava o jogo nas cenas pesadas.
- `KIT_CAMPO_TROCA` (0/1 = troca só naquele campo do entrelaçado, -1 = alterna a cada 10 s para medir;
  padrão 2 = qualquer campo, até medir qual é o certo).
- Vale para todos os ports de PS1 (Tekken 3 precisa ser refeito com o kit novo).

## 0.32.0 — 19/12/2026 (ganchos para o port ver som/CD parados e apertar botão)
Achado no port do Crash 3 (cena da abertura que para no port), testado no **PS2** real pela bancada.
- **`ps1/pad.c`/`pad.h`**: `ps2_pad_forcar` (0xFFFF = nada): botões que o port força apertados no controle 1;
  `ps1/video_gs.c` aplica depois de ler o controle no VBlank.
- **`ps1/spu.c`/`spu.h`**: `ps2_spu_n_kon` conta os KON do jogo.
- **`ps1/cdrom.c`/`cdrom.h`**: `ps2_cd_n_cmd` conta os comandos do jogo ao CD (fora o GetStat).
- Sem efeito em quem não usa (Tekken 3).

## 0.31.0 — 19/12/2026 (interpretador: load delay do R3000)
Achado no port do Crash 3 (o código carregado do disco roda no interpretador), testado no **PS2** real.
- **`ps1/interp.c`**: LB/LH/LW/LBU/LHU/MFC0/MFC2/CFC2 com o atraso de uma instrução do R3000: a instrução
  seguinte ainda lê o valor velho; se ela gravar o mesmo registrador, a carga se perde; LWL/LWR enxergam a
  carga pendente. A carga pendente é aplicada antes de sair para o código compilado e antes de uma IRQ.

## 0.30.0 — 19/12/2026 (BIOS: InitPAD com a libapi antiga; SPU: voz de uma vez só)
Achado no port do Crash 2 e do Crash 3 (Crash Collection 3 em 1), testado no **PS2** real pela bancada.
- **`ps1/bios_hle.c` + `ps1/pad.c`**: depois do `_patch_pad` (B0:57) a BIOS só deixa de gravar nos buffers do
  InitPAD se o jogo falar com o controle direto pela SIO (libpad nova, PadInitDirect: Crash 3). A libapi antiga
  (InitPAD + `_patch_pad` + `_remove_ChgclrPAD`, Crash 2) não toca na SIO e lê os buffers que a BIOS enche: com a
  0.29.0 o Crash 2 ficava sem controle. `ps2_pad_sio_jogo` (pad.h) marca o 1º comando 0x01 do jogo pela SIO.
- **`ps1/spu.c`**: voz que chega ao bloco com END e sem REPEAT (flags 1): no PS1 o envelope vai a 0 na hora; a
  SPU2 só entra em release. O ENVX lido passa a 0 quando o ENDX da voz liga e o primeiro END a partir do SSA não
  repete (até o próximo KON). Sem efeito visto no Tekken 3.

## 0.29.0 — 19/12/2026 (BIOS: InitPAD com a libpad da PsyQ)
Achado no port do Crash 3 (sem controle) e do Crash 2, testado no **PS2** real pela bancada.
- **`ps1/bios_hle.c`**: a libpad mais nova (PadInitDirect) chama InitPAD/StartPAD e logo faz o `_patch_pad`
  (GetB0Table, B0:57) para desligar a leitura de controle da BIOS e falar direto com a SIO. Depois do B0:57 a
  BIOS HLE não grava mais nos buffers do InitPAD (antes gravava a cada VBlank por cima dos da libpad).

## 0.28.0 — 18/12/2026 (BIOS: controle pela BIOS)
Achado no port do Crash 1 (os botões não chegavam ao jogo), testado no **PS2** real pela bancada.
- **`ps1/bios_hle.c`**: InitPAD/StartPAD/StopPAD (B0:12/13/14) e OutdatedPadInitAndStart/GetButtons (B0:15/16).
  A cada VBlank, como a BIOS do PS1, grava os controles (`ps2_pad_botoes`) no lugar que o jogo deu: palavra da
  PsyQ (bytes trocados, ativo em 0) no B0:15; buffers no formato da SIO (00, 41, botões) no B0:12. Jogos que
  falam direto com a SIO (Tekken 3) não chamam estas funções.

## 0.27.0 — 18/12/2026 (BIOS: GetC0Table/GetB0Table e o patch da libpad)
Achado no port do Crash 2 (Crash Collection 3 em 1), testado no **PS2** real pela bancada.
- **`ps1/bios_hle.c`**: B0:56/B0:57 devolvem tabelas falsas na RAM do kernel (0x7C00/0x7A00); B0[0x5B] aponta para
  0x7000, e as rotinas internas que a libpad da PsyQ chama depois do `_patch_pad` (0x7884, 0x7894) só voltam.
  Os NOPs que a libpad escreve caem nessa área livre.

## 0.26.0 — 18/12/2026 (BIOS: setjmp/longjmp e libc da tabela A0)
Achado no port do Crash 1 (Crash Collection 3 em 1), testado no **PS2** real pela bancada.
- **`ps1/bios_hle.c`**: `setjmp` (A0:13) e `longjmp` (A0:14) da BIOS. O Crash monta o `jmp_buf` da saída
  das interrupções (`SetCustomExitFromException`) com o setjmp da BIOS (o Tekken traz o próprio).
- **`ps1/bios_hle.c`**: libc da tabela A0 (abs, atoi, strcat/strncat, strcmp/strncmp, strcpy/strncpy, strlen,
  index/rindex/strchr/strrchr, toupper/tolower, bcopy, bzero, bcmp/memcmp, memcpy, memset, memmove, memchr,
  rand/srand). Antes devolviam 0 sem fazer nada.
- Com as duas, o Crash 1 passa do boot e desenha a abertura no console.

## 0.25.0 — 18/12/2026 (vinheta "Play" na abertura)
Pedido do Guilherme: achou estranho o estilo 3D da abertura e pediu uma entrada moderna com a logo da loja;
escolheu a proposta "Play" (prévia aprovada em vídeo) e pediu para valer nos próximos projetos.
- **`src/abertura.c`**: a vinheta da Retrogames agora é a "Play" (4,75 s): o triângulo de play vermelho da logo
  entra sozinho no centro com mola, pulsa, desliza para o lugar dele; o controle aparece atrás; RETRO e GAMES
  abrem da esquerda, de trás do play; um brilho corre nas letras; entram "MANUTENÇÃO . COMPRA . VENDA",
  "Patos de Minas - MG" e "apresenta". Fundo roxo escuro com um brilho no meio que acende (com pontilhado 4x4:
  sem ele o degradê mostra anéis). Som novo, sintetizado na hora: sopro (ruído filtrado que abre), batida grave
  com estalo quando o play assenta, dois toques agudos no brilho. Título e tela de apoio iguais; START pula
  como antes; com `vinheta_com_fundo` do tema, o fundo do jogo fica atrás da vinheta como antes.
- **A logo vem do CDR da loja** (`PROJETOS/logo marca 3d port ps2/LOGO RETROGAMES.cdr`): o CDR é do
  CorelDRAW 2025 e a libcdr do Ubuntu não o lê, então a fonte é a prévia 648x256 que o Corel guarda dentro do
  arquivo (`ferramentas/logo_play/logo retrogames vetor.png`). `ferramentas/logo_play/gerar_logo_play.py`
  recorta do fundo branco (alfa pela distância ao branco, cor sem o branco da borda), passa o cinza-escuro da
  marca para branco (a vinheta tem fundo escuro), separa controle / play / RETRO / GAMES / frase e grava
  `src/logo_play_dados.h` (cada parte já no tamanho e no lugar da tela; o play em 2x, desenhado com filtro
  bilinear em cor pré-multiplicada até 1,7x maior). ~29 mil pixels no total.
- **`kit.mk`**: `KIT_TELAS_OBJS` não leva mais a logo 3D (economiza os 300 KB de .bss do z-buffer dela). Ela
  continua no kit (`include/kit/logo3d.h`, `src/logo3d.c`) para quem a desenha nas próprias telas:
  `EE_OBJS += $(KIT_LOGO3D_OBJS)` (o Digimon, que a usa no menu dele).
- Conferido no PC: `testes/telas_pc.c` e um programa que grava a abertura em vídeo com a fonte msx real do
  PS2SDK e o som do kit (ASan/UBSan, sem aviso com -Wall -Wextra).
- **PS2 real** (bancada, 18/12, no Moonwalker, primeiro port a usar a abertura do kit): imagem certa (foto da
  captura), desenho no EE **4,9 ms por quadro** em média na abertura inteira (1677 quadros); o som gravado da
  placa de captura bate com o do PC (envelope com correlação 0,99). O pior quadro era 141 ms: a tabela do brilho
  do fundo (71 mil `powf`) era feita no 1º quadro da vinheta, com o som já tocando; agora é feita antes de a
  abertura começar (`glow_prepara`): pior quadro 14,5 ms. Revisão (ChatGPT; o Gemini não leu, o patch com os
  dados da logo passa de 100 KB): o som chamava `expf`/`sinf` a cada amostra da batida; agora tabela de seno de
  1024 pontos e decaimento multiplicativo (mesmo som: correlação 1,0000 com o de antes). Preparo antes do 1º
  quadro (som + tabelas, tela ainda preta) no PS2 real: 0,40 s.
- Pendência em cada port: sincronizar, conferir o log da abertura e, no Digimon, somar `$(KIT_LOGO3D_OBJS)`.

## 0.24.1 — 17/12/2026 (revisão do perfil)
Revisão ChatGPT + Gemini da 0.24.0 (ver ERROS.md, C16):
- `src/perfil.c`: confere CreateSema/CreateThread/AddIntcHandler2/StartThread e desfaz o que já criou se um falhar
  (antes ligava a interrupção do timer 1 mesmo sem tratador); limpa EQUF/OVFF antes de ligar; o log "ligado" e a
  troca de prioridade vêm antes de ligar o timer; no fim tira o tratador e apaga o semáforo; até 65535 amostras
  (os baldes são de 16 bits). `perfil.h` diz o que não é seguro (printf da thread do perfil no meio de um do jogo).
- `ferramentas/perfil_resumo.py`: log sem linhas de balde não trava mais esperando o stdin do addr2line; erro do
  addr2line aparece; com várias rodadas no mesmo log vale a última.
Testado de novo no PCSX2 (exemplo `PERFIL=1`): mesma saída.

## 0.24.0 — 17/12/2026 (perfil do EE por amostragem; ISO com ordem fixa)
Pedido do Guilherme ("pode fazer tudo", lista de pendências das ferramentas novas e do estudo de 15/12).
- **`include/kit/perfil.h` + `src/perfil.c`** (novo, opcional, só teste): perfil do EE por amostragem, tirado da
  Coletânea DK (`ps2/perfil_ee.c`). O timer 1 interrompe 2000 vezes por segundo e conta o EPC em baldes de 64
  bytes do código (`_ftext.._etext`, baldes no `malloc`); depois de N amostras uma thread de prioridade 32 imprime
  os baldes mais quentes (`PERFIL: <end> <amostras> <%>`, `PERFIL: fim`). `kit_perfil_liga(n)`,
  `kit_perfil_zona`/`kit_perfil_so_zona(z)` para medir só uma parte do quadro, `kit_perfil_total()`.
  No Makefile: `EE_OBJS += $(KIT_PERFIL_OBJS)`. No PC: `ferramentas/perfil_resumo.py jogo.log jogo.elf` (junta por
  função com o addr2line do `$PS2DEV`). Diferença da versão do DK: faixa de código pelos símbolos do linkfile (antes
  24 MB fixos, 768 KB de .bss) e a zona é escolhida em tempo de execução.
  Exemplo: `make -C exemplo PERFIL=1`. Testado no PCSX2 (17/12): 8000 amostras em 4 s, 100% em `main` (o laço de
  espera do exemplo), como esperado. No PS2 real foi usado pela Coletânea DK (17/12) na versão de lá.
- **Criador comum: `iso_ordem`** (`ferramentas/criador/nucleo.js`, opção do `criador.json`): os dados dos arquivos
  listados vão primeiro no disco, na ordem dada (ex.: o ELF e depois o arquivo grande que o jogo lê em sequência);
  a pasta raiz continua em ordem de nome, como a ISO 9660 exige. Ideia do port do Serious Sam (estudo de 15/12).
  Testes: `node ferramentas/criador/testar.js` (novo caso) e leitura pelo pycdlib (setores na ordem pedida).
  Nenhum port usa ainda; sem `iso_ordem` a ISO sai igual à de antes.
- Avaliado e **não feito**: o "frame log binário com thread" do Quake 2 PS2. O monitor do kit (0.7.0) já grava um
  registro binário de 64 bytes por quadro num anel que o IOP manda pela rede, sem escrita do EE em arquivo
  (o problema que o próprio autor do Quake viu: a gravação derrubava quadros). Fica como está.

## 0.23.0 — 15/12/2026 (reverberação da SPU do PS1 no chip de som do PS2)
Pedido do Guilherme: "Som com reverb no chip de som do PS2", no kit, para valer em todos os ports.
- **`iop/audsrv/src/ps1spu.c`**: a reverberação do PS1 agora toca na SPU2 (antes os registradores ficavam
  guardados e o efeito desligado). O eco da SPU2 é o mesmo algoritmo do PS1: os 22 endereços de 1DC0-1DFE vão
  para 0x2E4-0x33A do núcleo 0 (x4, em meias-palavras), os 10 coeficientes para 0x774-0x786, o mBASE vira o
  ESA (o fim da área, EEA, é o fim da RAM do PS1), EON -> VMIXEL/VMIXER, 1D84/1D86 -> EVOLL/EVOLR e o bit 7
  do SPUCNT liga o efeito (só depois de o jogo dar o mBASE). O eco sai ~8% mais curto (a SPU2 faz o efeito a
  24 kHz). Mapeamento: README do Tekken 3, "Som".
- **Eco do CD** (bit 2 do SPUCNT): o PCM do audsrv (o XA/CD dos ports) entra num eco igual no núcleo 1 (cópia
  dos mesmos registradores, área no fim da RAM da SPU2, zerada ao trocar o mBASE; MMIX do núcleo 1 com só o PCM
  na entrada molhada). O SOTN liga isso em algumas salas (comando de som 0x5A). O efeito do núcleo 1 segue o
  bit 7; o bit 2 só liga a entrada do PCM (desligado, o eco que estava lá some aos poucos, como no PS1).
  A limpeza da área começa num múltiplo de 64 bytes (o DMA anda de 64 em 64; mBASE do libspu como 0xFFFE).
- `KIT_SPU1_DADOS_MAX` (8 KB): o maior bloco de dados num pacote (antes só estava no código do IOP).
- **`include/kit/som_spu1.h`**: deixa de ser "interno da ps1/": port sem a camada ps1/ pode mandar os pacotes
  direto (o SOTN faz isso, AGPL).
- Port que usa a ps1/ (Tekken 3) ganha o eco sem mudar nada, se o jogo usar (o Tekken 3 não usa: 0 escritas em
  1DC0-1DFF no log). Pendência em cada port: sincronizar e ouvir.

## 0.22.0 — 04/12/2026 (qual PS2 está rodando; ideias das pesquisas de PS1/PS2/SNES)
Pedido do Guilherme: passar aos agentes o que as pesquisas de 04/12 acharam e melhorar o kit com isso.
- **`include/kit/console.h`** (novo, só cabeçalho): `kit_console_ler()` lê o `rom0:ROMVER` da BIOS e
  `kit_console_resumo()` dá a linha do log — "PS2: BIOS 2.20 E C 2006-09-05 (ROMVER …), IOP provavelmente PowerPC".
  Os PS2 Slim do SCPH-75000 em diante trocaram o IOP (o R3000A do PS1) por um PowerPC que o imita: som, CD e
  memory card podem mudar de tempo de um console para outro. Com o modelo no log fica fácil separar "erro do
  port" de "erro deste console". O tipo de IOP vem da versão da BIOS (2.20+) e é só **provável** (o PS2Ident
  confirma). `testes/console_pc.c` confere o texto no PC (com ASan/UBSan).
- Nada muda no build nem no ELF de quem não usa. Pendência em cada port: pôr a linha no log do começo.
- **Ideias anotadas para as próximas versões** (sem código ainda; estão em `ESTUDO_KIT_PS2_PORT.md`): vídeo do
  MDEC com a conversão de cor pelo IPU; mistura de cores do SNES no GS como no SNESticle (MIT); som e CD em
  streaming como nos jogos oficiais; MSU-1 opcional; depuração pela rede (ps2gdb) na bancada.

## 0.21.0 — 04/12/2026 (tema de cada jogo nas telas comuns)
Pedido do Guilherme: as telas antes do jogo (AJUSTES, teste do vídeo, trapaças, carregando, erro, o título e a
tela de apoio com o QR) com a cara de cada jogo, como no Super Mario World (cena do jogo atrás, caixas no estilo
das mensagens do jogo, a fonte do jogo, a moeda girando).
- **`include/kit/tema.h`** (novo): `KitTema` com as cores, o estilo das caixas (`KIT_CAIXA_LINHA` ou
  `KIT_CAIXA_DUPLA`, opacidade), moldura sim/não, títulos com contorno, e três ganchos do port: `fundo()` (a cena
  do jogo, escurecida pelo kit), `letra()` (a fonte do jogo, até 16 x 16, com cair na do PS2SDK onde faltar) e um
  ícone animado ao lado da linha marcada. `kit_tema_padrao()` dá as cores de sempre; `kit_tema()` passa a valer;
  `kit_tema_iris()` é a transição em círculo do Mario. A vinheta da Retrogames continua igual (com o fundo do jogo
  atrás só com `vinheta_com_fundo`).
- `ajustes.c` e `abertura.c` desenham pelo tema. **Sem `kit_tema()`, as telas saem ponto por ponto iguais às de
  antes** (`testes/telas_pc.c`: 22 telas, mesmo hash antes e depois).
- Nada muda no build dos ports: o desenho do tema (`src/tema_desenho.h`) entra no `kit_ajustes.o`, porque o
  Makefile do Tekken, o CMake do SOTN e o script do RnRR listam os arquivos do kit um a um.
- Arte do jogo só a dos arquivos do jogador, lida na hora; nunca no repositório nem no pacote.
- Revisão (ChatGPT + Gemini): a vinheta (marca da Retrogames) fica sempre na fonte do PS2SDK; ícone inválido
  zera as medidas; `letra_espaco` de 0 a 8; só C3 80..BF vira Latin-1 para a fonte do jogo; título com fundo que
  desistiu no meio volta ao preto.
- Fica com cada port (pendência em `docs/PENDENCIAS_KIT.md`): tirar a cena, a fonte e o ícone do jogo, os efeitos
  sonoros do jogo nos menus e a transição entre as telas.

## 0.20.0 — 04/12/2026 (AJUSTES: idioma só das telas; textos para os ports de PS1)
Pedido do Guilherme: a tela AJUSTES no SOTN, que ainda não tem tradução.
- **`KitAjustesJogo.idioma_so_telas`** (campo novo no fim; 0 = como antes): 1 = a linha Idioma diz "Telas do port em
  português/inglês" e "O jogo ainda é em inglês." no lugar de "Jogo e menus em ...". Quem inicia a struct na ordem
  com 4 valores continua igual (o 5º fica 0), mas com `-Wextra` o gcc avisa `missing initializer`: ponha `, 0`.
- Textos: o 240p dizia "O mais nítido, igual ao SNES." também nos ports de PS1 → "como no original." /
  "like the original."; "16:9: faixas pretas dos lados." passava da caixa do painel → "16:9: com faixas pretas." /
  "16:9: black side bars.".
- Testado no PC (as quatro telas em PPM, com a fonte msx): os textos cabem na caixa.

## 0.19.0 — 04/12/2026 (kit/ps1 conferido contra um PS1 de verdade: ps1-tests)
Pedido do Guilherme: a mesma conferência do SNES para o PS1. A referência são resultados gravados num console pelo
ps1-tests (github.com/JaCzekanski/ps1-tests, MIT). Relatório: `Playstation 2/_ESTUDO/estudos/teste-ps1-tests-2026-12-04.md`.
- **`ps1/testes/`** (novo, só PC; vai com a camada `ps1/`): `roda_testes_ps1.sh` baixa o ps1-tests e os cabeçalhos
  da PSn00bSDK (MPL, só tipos/macros) na pasta de trabalho e roda: `gte_fuzz_kit.c` (1100 comandos do GTE gravados
  num console), `mdec_kit.c` + `compara_mdec.py` (blocos 4/8 bits e quadro 15/24 bits), `gpu_pc/` (os 11 testes
  `gpu/` com foto da VRAM do console, rodados no desenho em software do `gpu.c` por um shim das funções da PSn00bSDK).
- Resultado: **GTE 1100/1100 igual ao console** (caminho rápido e completo). MDEC: dois desvios — o bloco não acabava
  no coeficiente 63 sem FE00h e o 15 bits cortava em vez de arredondar; nenhum aparece nos vídeos da Sony. GPU em
  software: perto do console (a maior parte 1 degrau de cor; semitransparência B/2+F/2 dá 30 onde o console dá 31).
- **`mdec.c`:** duas opções novas, **desligadas** (o ELF não muda): `-DKIT_MDEC_FIM_63` (o bloco acaba no coeficiente
  63, como o console) e `-DKIT_MDEC_ARREDONDA` (8 → 5 bits arredondando). Com as duas, o quadro de teste de 15 bits
  fica 94% igual ao console e nunca mais que 1 degrau. Desligadas porque o `tests/mdec_test.c` do Tekken compara com o
  jeito antigo: o agente do Tekken liga, acerta o teste e confere na bancada.
- Revisão (ChatGPT + Gemini): nome de teste validado no `roda_gpu.sh` (vai para um `rm -rf`), teste
  que não pinta nada, log do GTE sem casos e tabela/saída do MDEC de tamanho errado agora falham em vez de passar
  calados; `GetTimInfo` do shim aponta para o próprio TIM (como a PSn00bSDK); `w*h` ímpar no shim.
- Testado no PC: a suíte inteira (GTE, MDEC com e sem as opções, 11 testes de GPU); o `mdec_test` do Tekken com o
  `mdec.c` novo (opções desligadas) passa; a conferência do GTE pega um bit trocado de propósito.

## 0.18.0 — 04/12/2026 (logo 3D mais suave)
Pedido do Guilherme: deixar a logomarca 3D da abertura mais suave. A função e a animação são as mesmas
(`kit_logo3d_desenha`, `kit_logo3d_animacao`): nenhum port muda código, só sincroniza.
- **Beira arredondada (chanfro):** a borda das letras, do "play" e do contorno do controle virou um quarto de
  círculo de 2,6 texels, com luz própria e brilho especular (Blinn, e^32) que corre pela beira ao girar. A
  inclinação vem da distância até a borda (medida na imagem 2x, sem scipy), quantizada em 16 direções x 3
  inclinações; o .c faz uma tabela de cores (49 classes x 16 cores) uma vez por quadro, nada de luz por pixel.
- **Borda sem serrilhado:** a face lê a textura em bilinear (4 texels, alfa e cor pesados pelo alfa) só onde há
  borda; no miolo (4 texels cheios) continua o texel mais perto e no vazio (4 texels vazios) pula o pixel —
  marcas que o gerador grava em cada texel. A lateral pega a normal do chanfro (mais lisa) e também brilha.
- **Lateral mais barata:** cada texel de borda é um segmento reto na tela da frente às costas (2 divisões por
  coluna e um ponto por pixel do segmento), no lugar de até 48 pontos projetados um a um. `/15` da mistura virou
  `* 4370 >> 16` (igual para 0..3825) e `65536 / n` virou tabela: divisão inteira no EE custa ~37 ciclos.
- **Dados, formato 2:** `logo3d_tex` de 16 bits (alfa, cor, chanfro, vazio, miolo) e `logo3d_chanfro[]`; o .c
  recusa o `logo3d_dados.h` antigo (`#error`). `previa_vinheta.gif` refeito.
- **Medido no PS2** (bancada, `rgforge console`, os 300 quadros da animação, EE, 320 x 224, largura 240), na
  mesma hora e com o mesmo teste: antes 8,1 ms/quadro em média e pior 15,1 ms (q = 48, lateral girando);
  agora **10,1 ms em média e pior 11,5 ms** (q = 56). O pior quadro, que é o que pode estourar os 16,7 ms, caiu
  3,6 ms; o quadro parado subiu de ~7,5 para ~10 ms (a borda bilinear e a textura em 16 bits).
- **Revisão (ChatGPT + Gemini, 2 rodadas):** corrigidos — o engrossamento de 1 pixel do gerador deixava pixel
  preto na borda (agora pega a cor do vizinho); a tabela `65536 / n` perdia até 6% no branco (agora `2^20 / n`
  com a soma `>> 4`); `w * h` podia estourar o int (agora `w > MAX / h`, mais `px` nulo e posição/tamanho
  limitados, o que também segura o 16.16 da lateral); quase de perfil, um trecho da face com uma ponta além do
  horizonte do plano ia inteiro fora (agora só vai pelo caminho rápido com 0 < w < 8 nas duas pontas, o que
  segura o 16.16, e o resto vai pixel a pixel, fora de linha); o gerador agora aceita logo encostada na
  margem, recusa imagem sem logo e completa paleta com menos de 16 cores; `_Static_assert` só com inteiros
  (`KIT_LOGO3D_PROPORCAO_X10000`). Descartado: interpolar 1/w na lateral (a diferença de profundidade entre as
  pontas é ~2,5% e o erro do w linear fica em ~0,02%, menor que qualquer distância entre superfícies da logo).
- **Achado no EE (fica de lição):** a mesma conta do pixel como função `static inline` chamada em dois
  lugares deixou o quadro parado 2,5 ms mais lento (12,2 ms); com `always_inline` 11,3; o certo foi deixar o
  laço quente como estava e pôr o caminho raro numa função `noinline` à parte. Mexer no laço quente do EE
  sempre se mede na bancada: no PC a diferença não aparece.
- Testado no PC: sem aviso com `-std=c11 -pedantic -Wall -Wextra -Wdouble-promotion -Wfloat-conversion`; a
  prévia antes e depois conferida quadro a quadro; o caminho lento não roda em nenhum quadro da animação
  (contado no PC); o gerador dá o mesmo `logo3d_dados.h` no container e no PC do Guilherme.

## 0.17.0 — 04/12/2026 (modos de vídeo padrão dos testes na bancada)
Decisão do Guilherme, para todos os ports: o teste na bancada roda em **480p 4:3, 480p 16:9 e 240p 4:3**.
A captura UGREEN da bancada não sincroniza 240p (catálogo de erros do RnRR), então o 240p é conferido **só pelo
log**, e o **480i 4:3** fica só para fotografar o que o 240p desenha (mesmo tempo de quadro, 224 linhas).
- **`kit/teste_video.h`** (novo): `-DKIT_TESTE_VIDEO=<n>` só no ELF de teste (0 = 480p 4:3, 1 = 480p 16:9,
  2 = 240p 4:3, 3 = 480i 4:3; outro número não compila). `kit_teste_video(&video, &tela, &entrelacado)` troca as
  escolhas salvas pelo modo do teste e devolve 1 (o port não confirma nem grava os ajustes); sem a definição
  devolve 0, não mexe nas escolhas e só zera `entrelacado` (ELF de verdade igual). `kit_teste_video_nome()` para o log.
- **`ferramentas/bancada/matriz_video.sh [-m modos] -- <comando do port>`** (novo): roda o teste do port uma vez
  por modo, com `KIT_TESTE_VIDEO`, `KIT_TESTE_VIDEO_NOME` e `KIT_SEM_FOTO=1` no 240p no ambiente, e mostra a
  tabela (sai com 1 se algum modo falhou).
- Cada port liga isso no ELF de teste e no script de bancada dele (agente de cada port; ver a documentação de
  cada port). Nenhum ELF de verdade muda.
- Testado no PC: `testes/teste_video_pc.c` sem a definição e com os 4 modos (ASan/UBSan, `-Werror`), o 5º modo
  não compila; o header compila no gcc do EE; `matriz_video.sh` com um comando de mentira (variáveis, resumo,
  saída 1 com um modo falhando, modo desconhecido recusado).
- Revisão (ChatGPT + Gemini): `matriz_video.sh` executável, lista de modos vazia e `-m` sem argumento recusados;
  `_Static_assert` (`static_assert` em C++) pega `-DKIT_TESTE_VIDEO=<nome de enum>` (o `#if` lia como 0); textos
  acertados. O header compila em C e C++ (gcc do PC e do EE).

## 0.16.0 — 04/12/2026 (estudos de SNES: suíte de testes de vídeo e som, VRAM conferida no build)
Pedido do Guilherme: montar no kit o que os estudos de SNES deram e deixar os ajustes de cada port na documentação
dele, para o agente de cada port fazer a sua parte. Nada aqui muda um ELF: são ferramentas de PC.
- **`snes/testes/`** (novo, só ports de SNES): `preparar.sh <engine/src do Mario>` monta a pasta de trabalho
  (`$SNES_TESTES`, fora dos repositórios) com uma cópia do `snes/` do Mario com ganchos de teste
  (`prepara_fonte.py`), baixa as referências (ROMs de teste undisbeliever e gilyon; `SPC_DSP`/`Snes_Spc` do blargg,
  LGPL, só para medir) e compila os programas. **Vídeo:** Mesen 2 sem janela como referência
  (`video/mesen_foto.sh`, 0,7 s por ROM), `roda_rom` (PPU nova e antiga do Mario), `roda_todas.sh` (109 ROMs em
  ~3,5 min). **Som:** `som/roda_teste_som.sh <rom do SMW>` (~1 min) compara o caminho do port (player C +
  `dsp.c`) com o driver de som original da ROM no `Snes_Spc`, e cenários sintéticos do `dsp.c` com o `SPC_DSP`;
  com e sem a correção proposta do KON (`-DCORRIGE_KON`). Os 64 bytes do IPL saem do `apu.c` da cópia, não ficam
  no kit; ROM nunca entra.
- **`ferramentas/vram_orcamento.py <declaração.py>`** (novo, qualquer port): modelo do gsKit (tela em páginas de
  64x32/64x64, textura em blocos de 256 bytes) que confere, no PC, se cada modo de vídeo cabe nos 4 MB do GS e se
  o medido na bancada bate com o modelo; sai com 1 se não. Exemplo: `ferramentas/vram_exemplo_rnrr.py` (os 4
  modos medidos do RnRR batem byte a byte).
- Achados que ficaram para os ports (cada agente faz a sua parte; ver a documentação de cada port):
  `dsp.c` do Mario com o KON sem zerar a fase (duas vozes na mesma nota se cancelam: −22 dB); a PPU nova do Mario
  só desenha modo 1 e modo 7 simples; o núcleo do Mario erra `ADDW` (flag H), o wrap da página direta no modo
  emulação e trava no `BRK`; nesse núcleo o relógio da APU fica errado (32 ciclos forçados por acesso às portas).
- Testado no PC: `preparar.sh` numa pasta nova e de novo por cima (os ganchos não repetem); `roda_teste_som.sh`
  com os mesmos números do estudo; `roda_rom` + `mesen_foto.sh` no `cputest-basic`; `vram_orcamento.py` com o
  exemplo do RnRR.
- Revisão (ChatGPT + Gemini): caminhos com espaço e `SNES_TESTES` relativo (`realpath`); referência baixada pela
  metade não conta como pronta (undisbeliever sem ROMs, gilyon só sai do temporário se descompactou);
  `prepara_fonte.py` para com mensagem se o fonte do Mario mudar (sem `assert`); `mesen_foto.sh` apaga a foto
  antiga antes e não deixa o caminho quebrar o Lua; `roda_todas.sh` aceita ROM com espaço no nome;
  `vram_orcamento.py` recusa tamanho negativo e declaração sem modos (e avisa que a declaração é código do port);
  `replay_blargg` com atraso negativo, `roda_rom` com ROM curta, `dsp_sintetico`/`toca_smw` com argumentos e
  ROM conferidos. Suíte inteira de novo: mesmos números (som), 109 ROMs em 3 min 21 s (vídeo).

## 0.15.0 — 04/12/2026 (ideias do zelda3-ps2, testadas no RnRR)
Pedido do Guilherme: estudar o port do Zelda (github.com/gogeta456/zelda3-ps2, MIT) e trazer o que serve; antes, um
teste com tudo num port (RnRR, branch `teste/zelda3-ideias`; relatório em
`Playstation 2/_ESTUDO/estudos/teste-zelda3-no-rnrr-2026-12-04.md`).
- **`kit/fila_som.h`** (novo): a regra da fila circular de um audsrv — uma palavra sempre vaga (cheia ≠ vazia sem
  marca "vazio"), o leitor só anda com um bloco inteiro. No RnRR substituiu a marca `vazio` com som e ritmo iguais.
  Base para o audsrv único do kit (item A); nenhum port muda sozinho.
- **`kit/controle.h`:** `kit_controle_stick_8dir(e, estado, entra, sai)` — stick como direcional de 8 direções, zona
  morta redonda com histerese e setores iguais de 45°; `kit_controle_cancela_opostos(m)` — Esquerda+Direita (ou
  Cima+Baixo) juntas se cancelam. O `kit_controle_stick_direcional` antigo continua igual.
- **`kit_cartao`:** cada arquivo gravado é relido e comparado antes de apagar a outra cópia (`~NOME` antes de apagar
  `NOME`; `NOME` antes de apagar `~NOME`); se não confere, `kit_cartao_resultado()` dá `KIT_CARTAO_NAO_CONFERE`
  (-100) e a outra cópia fica. Muda o comportamento de todos os ports que gravam pelo kit (só mais seguro).
- **`testes/`** (novo): `teste_pc.c` (fila e stick, ASan/UBSan/alinhamento), `cartao_ps2/` e `stick_ps2/` (ELFs da
  bancada). `sincronizar.sh` não leva os builds deles.
- Testado: PC (`testes/teste_pc.c`: 2 milhões de passos na fila, stick em volta do círculo); PS2 da bancada:
  `teste_cartao` (4 gravações relidas iguais, mesmo tempo da 0.14.0), `teste_stick` (direções, zona e histerese com o
  ps2bot) e o RnRR inteiro com a fila e o stick (59,6 quadros/s, igual à base).
- Revisão (ChatGPT + Gemini): a cópia que não confere agora é **apagada** (etapa `APAGA_RUIM`) — um `NOME` ruim
  que ficasse seria lido no lugar do `~NOME` bom; o buffer é trocado antes da releitura (arquivo de um pedaço não
  passa por igual sem ler); no stick, raios presos em 1..127 e `sai <= entra` (sai 0 nunca soltava). O
  `teste_cartao` força a releitura errada (`-DKIT_CARTAO_TESTE`): `~NOME` ruim apagado com o `NOME` antigo intacto;
  `NOME` ruim apagado com o `~NOME` novo pronto; recuperação direta. Tudo passou no PS2 da bancada.
- 2ª rodada da revisão: gravação que falha pela metade (arquivo aberto) também apaga o arquivo criado; pedido de
  apagar recusado tenta de novo até 10 quadros (e mesmo sem conseguir fechar); a releitura começa com o complemento
  do esperado byte a byte; recusa do mcOpen da releitura também apaga; stick entra com `>=` (com 127, Direita e
  Baixo puros entram). PC e `teste_cartao` no PS2 passaram de novo.
- 3ª rodada: antes de apagar a cópia ruim, `VE_CARTAO` confere (mcGetInfo) que o cartão é o mesmo — trocado ou
  tirado no meio, nada é apagado (o arquivo de mesmo nome no outro cartão pode ser bom); `FECHAR` recusado 10 vezes
  também apaga o arquivo sem conferir; recusas zeradas em cada etapa nova. `teste_cartao` no PS2: OK.

## 0.14.0 — 04/12/2026 (trapaças em port nativo, K14)
- **`kit/trapacas.h`:** `trapacas_aplica_cb(t, ler, escrever, ctx)` aplica as trapaças por funções do port, que
  traduzem o endereço do código (PS1 0–0x1FFFFF, SNES 0–0x1FFFF) para a variável dele: serve para port nativo, sem
  a RAM do console num bloco só (o SOTN é o primeiro). `trapacas_confere_cb(t, conhece, ctx)` tira inteira a
  trapaça com algum endereço que o port não sabe ler (condições) ou escrever (80/30); ela fica inválida na lista. Condição D0/D1/E0/E1 que o port não sabe ler pula o
  código seguinte. O `trapacas_aplica(t, ram)` de sempre virou o caso da RAM contígua (mesmo resultado; Tekken,
  Mario e RnRR não mudam nada).
- **`ferramentas/testar_trapacas.c`:** teste no PC (RAM contígua, port nativo, conferência, SNES).
- Testado: host (gcc, o teste novo) e EE (compilado sem aviso); no SOTN, ver o LEIA-PRIMEIRO de lá.

## 0.13.3 — 03/12/2026 (2ª rodada da revisão do criador)
- `nucleo.js`: `elf`, `title.cfg` e `leia_me` com nomes diferentes; nomes repetidos conferidos em cada destino (pasta
  APPS e raiz da ISO), não juntos; o campo de sistema do PVD também só em ASCII.
- `criar.js`: temporário curto na mesma pasta (nome longo passava de 255 bytes); `--data` só no formato
  `AAAA-MM-DDTHH:MM[:SS][Z|±HH:MM]` e dia que não existe é erro. Não rode dois `criar.js` na mesma pasta ao mesmo tempo.
- `montar_criador.py`: `elf`/`leia_me` com a mesma regra do `nomeSimples`.
- `sincronizar.sh`: `revisoes/` e `.equipe/` sem commit na base não marcam a cópia como `+mudanças`.
- Testado: host (`testar.js`, com a data do PVD em UTC e os casos novos) e Tekken (`make test`, build).

## 0.13.2 — 03/12/2026 (revisão da equipe do criador)
- `nucleo.js`: nomes de arquivo do `jogo.js` e do `criador.json` têm de ser simples (sem pasta, `..` ou letra que o
  FAT32 recusa) e não podem repetir (sem diferenciar maiúsculas); o limite de 4 GB do ZIP conta o diretório
  central, e o erro diz o que fazer; textos do PVD da ISO só em ASCII.
- `criar.js`: temporário com nome único (duas execuções no mesmo destino); `--data` inválida é erro e aceita `Z`
  (UTC); pede o Node 20+ (`fs.openAsBlob`) com mensagem.
- `modelo.html`: o `id` do `showDirectoryPicker` fica dentro de 32 letras. `montar_criador.py` valida `pasta`,
  `iso_nome` e `elf`. `ps2_cdrom_caminho` recusa variante negativa.
- Testado: host (`testar.js` com os casos novos) e Tekken (`make test`; `make iso` duas vezes com a mesma data = a
  mesma ISO; a ISO no PCSX2 como disco; página no Chrome sem janela).

## 0.13.1 — 03/12/2026
- `ps2_cdrom_caminho` virou `static inline` no `ps1/cdrom.h`: o `som.c` usava e o teste do som do Tekken (que liga
  só o `som.c`) não achava a função. Sem mudança no que faz. Testado: Tekken `make test` e build.

## 0.13.0 — 03/12/2026 (criador comum: pasta APPS e ISO para o OPL)
Pedido do Guilherme: o criador da ISO e do ELF com as pastas APPS igual em todos os ports.
- **`ferramentas/criador/`** (ver o README de lá): `nucleo.js` (CRC32, ZIP e ISO9660 em Blob de fatias — os
  arquivos grandes do jogo não são lidos inteiros —, `arquivosParaGravar` nos modos `app`, `iso` e `dois`),
  `modelo.html` (a página do jogador: escolher a cópia, formato, gravar no pendrive ou baixar ZIP/ISO),
  `montar_criador.py` (um HTML só, com o ELF e o LEIA-ME), `criar.js` (o mesmo no PC, para os agentes e o
  `make pacote`) e `testar.js`. O port dá o `criador.json` (nomes, pasta, ID da ISO) e o `jogo.js` (reconhece e
  confere a cópia). Veio do Criador do Tekken 3 e do Gravador do Mario (ISO como a do pycdlib, testada no OPL).
- **`ps1/cdrom.c`, `ps1/som.c`:** com a pasta no disco (`cdrom...`, o ELF rodando de dentro da ISO), também
  tentam `NOME;1` (`ps2_cdrom_caminho`, `cdrom.h`).
- Testado: host (`testar.js`: pasta, ISO lida de volta e pelo pycdlib, ZIP pelo zipfile, criar.js com a mesma
  data = ISO igual byte a byte, HTML montado); Tekken V62: `make iso` com o disco de verdade (662 MB) e a ISO
  rodando no PCSX2 como disco (`rgforge pc arquivo.iso`) até o vídeo de abertura; a página no Chrome sem janela
  com o disco de verdade (os três modos, sem erro de JS). No console pelo OPL: falta (a ISO não passa pelo
  copiador da bancada).

## 0.12.1 — 03/12/2026 (revisão da equipe do 0.12.0)
- `ps1/exe.c`: o nome do `BOOT` do SYSTEM.CNF é comparado sem diferenciar maiúsculas (um `slus_004.02` em
  minúsculas não achava o arquivo na ISO, que guarda em maiúsculas).
- `ferramentas/comprimir_elf.sh`: recusa saída igual à entrada (o ELF com as seções originais se perdia).
- `ferramentas/gerar_icone.py`: título longo e `--nome` fora do ASCII viram erro com mensagem (antes: `assert`,
  que o `python3 -O` pula, e o nome era cortado pelo número de letras, não de bytes). Ícone do Tekken igual.
- `src/ajustes.c`: `kit_ajustes_erro` aceita `linhas` NULL.
- Descartados (não são erros nos usos de hoje): `ps2_cod_registrar` a cada carga sem liberar a
  cópia anterior e leitura curta que já escreveu parte da RAM — o EXE é carregado uma vez por boot e, se falhar,
  o port mostra a tela de erro e sai; um carregamento bom depois reescreve a faixa inteira.
- Testado: host (gerar_icone igual; saída = entrada recusada) e Tekken (build, `make test`, PCSX2).

## 0.12.0 — 03/12/2026 (o que o Tekken 3 tinha de genérico vem para a base)
Da verificação do Tekken 3 com as ferramentas novas (`_ESTUDO/estudos/desembaracar/tekken3-2026-12-03.md`).
- **`ps1/exe.c` + `ps1/exe.h`:** carregador do PS-X EXE que estava no `main.c` do Tekken:
  `ps1_exe_carregar_arquivo` (arquivo solto), `ps1_exe_carregar_do_disco` (ISO9660 da faixa 1: `BOOT` do
  `SYSTEM.CNF`, pastas, corpo a partir do 2º setor; `padrao` se não tiver SYSTEM.CNF) e
  `ps1_exe_registradores` (pc, gp, sp/fp como a BIOS deixa). Cabeçalho conferido num lugar só (assinatura,
  cabe na RAM, cabe no arquivo). Mesmo comportamento do Tekken V61.
- **`ps1/jogo_ganchos.h`:** a lista do que a camada PS1 chama e o port fornece (despacho, nativas de
  overlay, cartão), com quem fornece no Tekken. `interp.c` e `video_gs.c` incluem ele em vez de `extern`
  soltos; o compilador confere o protótipo nos dois lados. `ps1/README.md` lista tudo.
- **`kit_ajustes_erro` / `kit_ajustes_erro_disco`** (`kit/ajustes.h`): tela "JOGO NÃO ENCONTRADO" igual em
  todos os ports (onde pôr o arquivo, nome esperado, uma linha de detalhe; PT/EN). Antes o Tekken voltava ao
  navegador sem dizer nada.
- **`ferramentas/comprimir_elf.sh`:** o compressor do ELF (ps2-packer lzma, stub compilado do fonte) que o
  Tekken, o SOTN e o Digimon tinham copiado. Cache em `~/.cache/ps2-port-kit/` (usa o antigo do SOTN se já
  existir). Uso: `bash ../kit/ferramentas/comprimir_elf.sh entrada.elf saida.elf`.
- **`ferramentas/gerar_icone.py`:** o ícone 3D do save no Memory Card do PS2 (Tekken e Digimon tinham
  cópias), agora com rótulo, título, nome e prefixo pela linha de comando. Com os valores de cada port os
  dados saem iguais byte a byte (só muda a 1ª linha do comentário).
- **`sincronizar.sh`:** `.equipe/` e `revisoes/` (resultado do `revisar.sh` rodado na base) ficam fora da
  cópia: com eles o `--conferir` falhava em todos os ports (ERROS C13).
- `src/abertura.c`: dois avisos de sinal (`-Wsign-compare`) que impediam compilar no PC com `-Werror`
  (teste das telas do Tekken). Sem mudança no que faz.
- Testado: host (Tekken: `make test` com as telas do kit, abertura, erro e trapaças PS1), PCSX2 (Tekken V62:
  abertura → vídeo; sem o disco → tela de erro; com TRAPACAS.TXT → lista) e PS2 real pelo pendrive (Tekken V62
  comprimido por `ferramentas/comprimir_elf.sh`: abertura do kit, jogo, luta Xiaoyu x Jin).

## 0.11.0 — 03/12/2026 (telas iguais em todos os ports)
Pedido do Guilherme: abertura (com a logomarca 3D no lugar do cubo e o QR code), AJUSTES e trapaças iguais em
todos os ports. Antes só a camada SNES tinha (RnRR); o Tekken 3, o Yu-Gi-Oh e o Mario têm cópias próprias, e o
SOTN e o Digimon não têm.
- **`kit/abertura.h` + `src/abertura.c`** (base, para qualquer port): `kit_abertura(&KitAbertura)` faz a vinheta
  (partículas + logo 3D + "MANUTENCAO . COMPRA . VENDA" + "Patos de Minas - MG" + "apresenta"), o título do port e
  a tela "Apoie o projeto" com o QR do Pix (`src/abertura_qr.h`, que era `snes/abertura/intro_qr.h`). O port só dá
  `mostra(quadro 320 x 224, brilho)` (gsKit, GS próprio...), `botoes()` (START/X) e o som (`som_livre`,
  `som_manda`, taxa). Mesmas cenas, tempos e textos da camada SNES. `snes/abertura/intro.c` virou a ligação com o
  gsKit/libpad/audsrv (as funções `ksnes_*` continuam iguais para o RnRR).
- **`kit/ajustes.h` + `src/ajustes.c`** (era `snes/ajustes/formato.c`): `kit_ajustes`, `kit_ajustes_carregando`,
  `kit_ajustes_confirma`, `kit_ajustes_trapacas`, com `kit_ajustes_jogo(&KitAjustesJogo)` para o título, as
  pastas e `sem_16_9` (jogo só 4:3: linha Tela fixa, "Este jogo é só 4:3."). `snes/ajustes/formato.{c,h}` ficam
  com os nomes antigos (`formato_*`) e os valores do `jogo_snes.h`. Tela AJUSTES **idêntica pixel a pixel** à 0.9.6
  (renderizada no PC, 240p e 480p).
- **`kit/trapacas.h` + `src/trapacas.c`** (era `snes/trapacas.c`): ganhou o GameShark do PS1 (do Yu-Gi-Oh: 80, 30,
  D0, D1, E0, E1; RAM de 2 MB) com `kit_trapacas_le(t, KIT_TRAP_PS1, ...)`; `trapacas_le` continua no formato do
  SNES. TRAPACAS.LIG nos dois formatos. Testado no PC (ler, ligar, aplicar, condicionais, gravar e religar).
- **`kit/desenho.h`** (era `snes/desenho.h`; o de snes/ guarda os nomes `KSNES_*`).
- `kit.mk`: `KIT_TELAS_OBJS` (abertura, ajustes, trapaças, logo 3D) — opcional, com `-ldebug`. A logo 3D saiu do
  `KIT_OBJS` (300 KB de z-buffer na .bss só para quem usa a abertura).
- RnRR: o `compilar_port_ps2.sh` precisa de `src/abertura.c src/ajustes.c src/trapacas.c src/logo3d.c` no
  `KIT_FONTES` (feito na sincronização). PS2 real (RnRR, `host:`): abertura começou e terminou; a foto não sai
  (a UGREEN não pega o 240p deste jogo), quadros conferidos no PC.

## 0.10.0 — 03/12/2026 (logomarca 3D na abertura)
- **`kit/logo3d.h` + `src/logo3d.c`:** a logomarca da Retrogames (controle + "play" vermelho + RETRO GAMES)
  extrudada em 3D, com lateral iluminada, desenhada pela CPU no canvas 0x00RRGGBB das aberturas. Substitui o
  cubo dourado da vinheta. `kit_logo3d_desenha(px, w, h, cx, cy, largura, altura, ay, ax, nivel)` e
  `kit_logo3d_animacao(q, &ay, &ax)` (entra com duas voltas freando, para de frente em 90 quadros e balança de
  leve). Frente/costas por mapeamento inverso (uma divisão por pixel), lateral pelos texels de borda, z-buffer
  estático (`KIT_LOGO3D_MAX_PX` = 320 x 240 floats, 300 KB na .bss). Só float, sem malloc, sem double
  (conferido com `-Wdouble-promotion`).
- **Dados:** `src/logo3d_dados.h` é GERADO por `ferramentas/logo3d/gerar_logo3d.py` a partir de
  `ferramentas/logo3d/logo loja retrogames.jpg` (256 x 83 texels, 16 cores, 2134 texels de borda). A linha
  "MANUTENÇÃO . COMPRA . VENDA" fica fora da peça 3D (fina demais) e vira texto na abertura.
  `ferramentas/logo3d/previa.c` gera no PC os quadros da vinheta (para ver sem o console).
- **`snes/abertura/intro.c`:** cubo (e `glow_line`) saem; entra a logo 3D. O texto grande "RETROGAMES" saiu
  (o nome já está na logo); no lugar, "MANUTENCAO . COMPRA . VENDA" em y = 138, e o brilho (`sweep`) passa pela
  logo depois que ela para. "Patos de Minas - MG" e "apresenta" continuam.
- `kit.mk`: `kit_logo3d.o` no `KIT_OBJS`; a regra `kit_%.o` passa a depender também de `src/*.h` (regra de
  padrão: não vira alvo padrão de quem inclui o `kit.mk` antes do `all`).
- **Ports que listam os fontes do kit à mão** (RnRR pelo `compilar_port_ps2.sh`, SOTN pelo patch do psyz):
  somar `kit/src/logo3d.c` (e `-I kit/src` não é preciso: o .c inclui o `logo3d_dados.h` ao lado dele).
- **Ports de PS1 com abertura própria** (Tekken 3 `ps2/runtime/abertura.c`, Yu-Gi-Oh, SOTN): trocar a chamada
  `cubo(...)` por `kit_logo3d_animacao` + `kit_logo3d_desenha` (Tekken: canvas 256 x 224 com pixel largo, usar
  largura ~200 \* 0,8 e `V_CY`).
- Testado no PC (prévia, 0,16 ms/quadro) e **medido no PS2** (EE, 320 x 224, largura 240, os 300 quadros da
  animação): com uma divisão por pixel dava 12,6 ms/quadro (pior 19 ms) — passava do quadro de 16,7 ms. A face
  passou a dividir só a cada 16 pixels (u, v em 16.16 e w em linha reta no trecho; perspectiva leve, diferença
  invisível na prévia, < 250 pixels de borda por quadro): **8,1 ms/quadro, pior 15,0 ms** (o pior é a lateral
  girando, de q = 30 a 60). `-O3 -ffast-math` só ganhava 14%. Falta medir a abertura inteira com o monitor; se
  algum quadro passar de 16,7 ms na volta, a vinheta só anda mais devagar ali (o som segue pela fila).
- Compilado com o PS2SDK dentro do RnRR (abertura da camada snes/). A 0.10.0 foi feita por outro agente; fechada
  e commitada a pedido do Guilherme (03/12, 21h) para todos os ports usarem a mesma abertura.

## 0.9.6 — 03/12/2026 (16:9 só no 480p)
- Decisão do Guilherme para todos os ports (como no Mario v0.14.1; no RnRR em 765b707/6e816b5): **16:9 só no
  480p**. No 240p cada pixel do SNES no 16:9 fica com 1,5 ponto (largura 512, colunas de 1 e 2 pontos) ou 3,75
  (1280). `snes/ajustes/formato.h`: `formato_16_9_vale(video)`; `formato.c`: no 240p a linha Tela mostra 4:3 em
  cinza, sem setas, e o painel diz "O 16:9 é só no 480p. / No 240p a imagem fica 4:3." (EN também); a escolha
  16:9 fica guardada e volta no 480p. O port continua decidindo o vídeo e a troca da opção (use
  `formato_16_9_vale`). Conferido renderizando a AJUSTES no PC (240p e 480p).
- Ports de PS1 do kit (Tekken 3, SOTN, Digimon) não têm opção 16:9: nada a mudar. Fora do kit, o Yu-Gi-Oh tem.

## 0.9.5 — 03/12/2026 (relatório do RnRR depois da 0.9.4)
- `desligar_ps2.sh`: a prova principal de "ligado" passa a ser o contador de leituras dos controles da ps2bot
  (`ps2ctl status`, `p1/p2_leituras` sobe com o PS2 lendo os controles — OSD, uLaunchELF, jogos), mais o ping (o
  PS2LINK parado não lê os controles, mas responde na rede). A captura não decide mais (errou nos dois sentidos).
  Sem prova, olha de novo 6 s depois (pode estar ligando) e só então considera desligado; cada `off` a mais
  precisa de prova nova (o 1º `off` no navegador do sistema só volta ao menu). Ideia do agente do RnRR. PS2 real:
  já desligado (nada), uLaunchELF (desligou), PS2LINK (desligou pelo ping; o contador fica parado ali).
- `snes/abertura`: `ksnes_intro_em(gs, vram, ...)` desenha a abertura numa área de VRAM do port
  (`KSNES_INTRO_VRAM_BYTES`, 320 x 224 CT32); `ksnes_intro` chama com 0 (pede ao gsKit, como antes). No 480p do
  RnRR sobravam 80 KB e a abertura era pulada sem aviso.

## 0.9.4 — 03/12/2026 (pedidos do RnRR depois do item C)
- `desligar_ps2.sh` com duas provas: ping (rede do PS2LINK, testes por `host:`) e captura (`ps2tela --sinal`). Ligado
  = ping responde OU a captura tem imagem; sem prova de que está ligado, não manda o `off` (que liga um PS2
  desligado). Depois do off: se havia ping, espera o ping sumir (até 2 offs); senão, confere a captura e não manda
  outro off às cegas. No RnRR em 240p a UGREEN mostra "No Signal" com o PS2 ligado, e o ps2tela antigo ficava num
  quadro velho depois de desligar — por isso a captura sozinha errava. PS2 real: já desligado (nada feito),
  uLaunchELF sem rede (desligou pela captura) e PS2LINK (desligou pelo ping), os três certos.
- `KIT_SEM_PRINTF`: `kit/saida.h` (interno) faz as mensagens `printf` do controle, cartão, som e armazenamento
  sumirem com `-DKIT_SEM_PRINTF` (no `kit.mk`: `KIT_SEM_PRINTF=1`) — para o ELF de lançamento sem log. Os textos de
  estado (`kit_som_estado`, `kit_arm_mensagens`) continuam.
- Fica como limitação conhecida (ERROS K12): BIOS com `XSIO2MAN` e sem `XPADMAN` (nenhuma conhecida) para em
  "PADMAN falhou"; antes o RnRR caía num padman embutido.

## 0.9.3 — 03/12/2026
- `desligar_ps2.sh`: o `off` da ps2bot segura o botão, e com o PS2 **já desligado** isso o **liga** (visto no PS2
  real). Agora confere primeiro pelo `ps2tela --sinal` e só manda o `off` se houver imagem. Pode ter sido a causa
  dos "não desligou" do RnRR (um `ps2ctl off` a mais depois do script já ter desligado). Regra: nunca mandar
  `ps2ctl off` às cegas; usar o `desligar_ps2.sh`.

## 0.9.2 — 03/12/2026 (revisão da 0.9.1)
- `desligar_ps2.sh`: só a resposta "nao" do `ps2tela --sinal` conta como desligado (erro ou demora do ps2tela = não
  deu para saber, tenta de novo); até 3 tentativas; sai 3 também quando o `ps2ctl off` falha e não dá para conferir.
  No PS2 real, num dos testes o console só desligou no 3º `off` — o defeito que o RnRR viu; agora o rgforge pega.
- `kit_controle_usa_x()` devolve -1 com X pedido e o controle ainda não iniciado, e o `kit_cartao_iniciar` recusa
  nesse caso (antes carregaria MCMAN comum com XSIO2MAN depois). Com o XPADMAN falhando, o cartão segue no X
  (combina com o XSIO2MAN).
- `confere_irx.py` confere o cabeçalho (ELF32 little-endian, tabela de programas dentro do arquivo).
- Revisão: o achado "o confere_irx.py não chega aos ports" não procede (o `sincronizar.sh` leva `ferramentas/`).
- PS2 real: teste com e sem módulos X de novo (as duas portas, cartão da porta 1 lido).

## 0.9.1 — 03/12/2026 (pedidos do relatório do RnRR)
- **Módulos X da BIOS:** `kit_controle_modulos_x(1)` antes de `kit_controle_iniciar` carrega `rom0:XSIO2MAN`/
  `XPADMAN`, e o `kit_cartao_iniciar` passa a usar `XMCMAN` (com `SECRMAN` se faltar)/`XMCSERV` e
  `mcInit(MC_TYPE_XMC)` — o arranjo dos jogos comerciais, que o modo ISO do OPL espera (exigência medida no RnRR).
  BIOS sem `XSIO2MAN` cai nos comuns. `kit_controle_usa_x()` diz o que ficou. Padrão 0: nada muda para quem não pede.
  PS2 real (teste à parte, `host:`): com e sem X, as duas portas abrem e o cartão da porta 1 é lido.
- **Monitor fora do kit.mk:** `make -s -f kit/kit.mk KIT_DIR=kit kit-lista-monitor` lista as fontes e os IRX do
  monitor; `ferramentas/confere_irx.py` faz a conferência do FileSiz múltiplo de 4 (o `kit.mk` passou a usá-lo; antes
  eram duas cópias em uma linha, e o script do RnRR tinha a terceira).
- **Bancada:** `ferramentas/bancada/abrir_ps2link_mc0.sh` — o ambiente vence o `bancada.conf` (`PS2LINK_POS=6 bash
  ...` usa 6; achado da revisão do RnRR). Novo `ferramentas/bancada/desligar_ps2.sh`: `ps2ctl off` e confere pela
  captura (`ps2tela --sinal`, "No Signal" da UGREEN) que desligou; tenta de novo; sai 3 se continuar ligado. O
  `rgforge` usa no fim. Pede o `ps2tela` novo (AUTOMACAO_PS2: `--sinal` e vigia que reabre a captura quando ela
  congela na troca de modo de vídeo) instalado pelo `instalar.sh` (sudo).

## 0.9.0 — 03/12/2026 (desembaraçar D, E, F)
- **D — camada SNES:** `snes/desenho.h` com a paleta comum (`KSNES_DOURADO`, `_TEXTO`, `_CINZA`, `_BRANCO`) e o
  corpo do `fill()` (`KSNES_FILL_CORPO`), antes copiados em `abertura/intro.c` e `ajustes/formato.c`. É macro e não
  função para o código de máquina ficar **idêntico** (com função inline o gcc reordenava registradores na AJUSTES;
  objdump de `intro.o` e `formato.o` igual antes/depois). A tela "APOIE O PROJETO" não fala mais do Tekken 3 fixo:
  `JOGO_SNES_APOIO_L3`/`_L4` do `jogo_snes.h` (padrão "proximos ports."); o RnRR define o texto de antes.
  Comentários do `snes/arquivos/files.c` sem `RNRR.OPT`/`RNRR.TMP` fixos.
- **E — API:** saiu `kit_controle_apertados` (ninguém usava). `kit_spu1_*` saiu do `kit/som.h` para
  `kit/som_spu1.h`, interno da camada `ps1/` (só o `ps1/spu.c` usa).
- **F — formato do monitor num lugar:** `iop/rgmon` inclui o `kit/monitor.h` (caminho relativo, vale com qualquer
  `IOP_INCS`) e tira dele `MAGICO`, o tamanho do registro e do cabeçalho, com `_Static_assert` (64 e 128).
  `rgmon.irx` **idêntico** byte a byte. `rgmon.py` confere o mágico e o tamanho do registro contra o `monitor.h`
  quando ele está ao lado (só avisa).
- Fora do kit, no mesmo dia: **G** (`recomp65816/harness.py`, parte em C comum aos dois testes; 17/17, 12/12,
  diferencial 0) e `rgforge console --pasta` (o `host:` é a pasta do ELF: jogos que leem o disco ao lado dele).
- Revisão da equipe (3 achados, corrigidos): dependência do `rgmon.irx` no `monitor.h` (`kit.mk` e
  `iop/rgmon/Makefile`); `rgmon.py` confere 8 seções e 3 valores, não só a soma; `KSNES_FILL_CORPO` em
  `do { } while (0)`. Tekken 3 com a 0.9.0: código e dados do ELF idênticos à 0.8.1 (só o `.debug_info` muda).
- `.gitignore` (saídas do `exemplo/` e `__pycache__`) e `sincronizar.sh` sem levar saídas de compilação aos ports
  (o primeiro commit da 0.9.0 tinha levado o `exemplo/build` para o git por engano; tirado do índice).

## 0.8.1 — 03/12/2026
- `ps1/io.c`: o `#include "kit/diagnostico.h"` da 0.7.1 (C) quebrou o `make test` do Tekken 3 (testes no PC
  compilam `io.c` sem `-I kit/include`). O include passou para dentro do `#ifdef _EE`, único lugar que usa
  `kit_relogio`. Achado ao sincronizar a 0.8.0; `make test` e `make` do Tekken OK.

## 0.8.0 — 03/12/2026 (desembaraçar A: IOP num lugar só)
- **`kit/iop.h` + `src/iop.c`:** reiniciar o IOP com prazo (`kit_iop_reiniciar`, máx. 10 min), preparar
  (`kit_iop_preparar`: `SifInitRpc` + patches do sbv **uma vez por reinício**, só marca se os dois deram certo),
  `kit_iop_invalidar` (para port que reinicia o IOP por conta própria), `kit_iop_carregar` com 3 resultados
  (`KIT_IRX_CARREGOU` / `NAO_LIGOU` / `RECUSOU`), `kit_iop_ultimo(id, res)` e `kit_iop_ultima_msg()`.
  Armazenamento, som e monitor deixam de ter cada um o seu `carregar` e o seu `SifInitRpc` + `sbv_patch_*`.
  **Mensagens e passos do log iguais à 0.7.1.**
- Diferença: o som e o monitor agora também aplicam `sbv_patch_disable_prefix_check` (o armazenamento sempre
  aplicou); inofensivo para carga por buffer.
- `kit.mk`: `KIT_IOP_OBJ` (`kit_iop.o`) entra no `KIT_OBJS` **e** no `KIT_MONITOR_OBJS`; as funções são *weak*,
  então quem soma os dois não tem símbolo duplicado (testado). Não é `.a`: Makefiles que fazem
  `-include $(EE_OBJS:.o=.d)` leriam o `.a` como Makefile (visto no Tekken 3).
- **Ports que listam os fontes do kit à mão** (SOTN pelo patch do psyz, RnRR pelo `compilar_port_ps2.sh`):
  somar `kit/src/iop.c`.
- Testado num ramo à parte (`teste/iop-unico`) antes de entrar: compila o exemplo, o demo rg_vu1 (só monitor e
  monitor + armazenamento + som) e o Tekken 3 completo; PS2 real, demo com `kit_arm_preparar` + `kit_som_iniciar`
  + monitor: 5/5 iguais ao kit 0.7.1 (USB ok, som ok, monitor ok, 16,68 ms/quadro). Duas revisões da equipe
  (ChatGPT + Gemini): 11 + 3 achados, corrigidos (um fica documentado: os patches rodam fora do prazo do reset,
  como na 0.7.1).
- K11: 10/10 sem travar no laço de diagnóstico (marcas por passo); segue aberto como intermitente.

## 0.7.1 — 03/12/2026 (desembaraçar B e C)
Primeiras correções da verificação `rg-desembaracar` (`_ESTUDO/estudos/desembaracar/kit-e-ferramentas-2026-12-03.md`).
- **C — relógio do EE num lugar só:** `ps1/video_gs.c` (`agora_ee`), `ps1/io.c` (`ee_count`) e `src/monitor.c`
  (`relogio`) passam a usar `kit_relogio()` de `kit/diagnostico.h`; `294912000u / 30u` virou
  `KIT_CICLOS_POR_MS * 1000u / 30u`. **Código de máquina idêntico** (objdump de `video_gs.o`, `io.o` do Tekken 3 e de
  `monitor.o`, antes e depois).
- **B — configuração da bancada num lugar só:** `~/.config/retrogames/bancada.conf` (modelo em
  `ferramentas/bancada/bancada.conf.exemplo`: IP do PS2, máscara, gateway, IP do PC, porta do monitor, vídeo,
  posição do PS2LINK). Lido pelo `kit.mk` (padrões do monitor, só no `monitor.o`), pelo `rgmon.py`, pelo `rgforge` e
  pelo `ferramentas/bancada/abrir_ps2link_mc0.sh` — que veio do port do RnRR (o `rgforge` ia buscá-lo dentro do port).
  Sem o arquivo, valem os padrões de antes. Testado: `kit.mk` com o arquivo real e com um de teste (só os valores
  presentes mudam); `rgforge console` + `rgmon.py` no PS2 real (1.090 quadros, 0 perdidos).
- Achado no teste: o monitor **travou 1 vez em ~10 execuções** logo depois de carregar o `rgmon.irx` (antes da
  mensagem "monitor: ativo"). Não é do B/C (código idêntico). Em investigação: ver `ERROS.md` K11.

## 0.7.0 — 03/12/2026 (monitor pela rede)
- `kit/monitor.h` + `src/monitor.c` + `iop/rgmon` + `ferramentas/rgmon.py`: monitor de
  desempenho pela rede, **opcional** (`EE_OBJS += $(KIT_MONITOR_OBJS)` e `-DKIT_MONITOR`; sem
  isso nada entra no ELF e as macros somem). O jogo grava 64 bytes por quadro num anel não-cacheado
  (tempo do quadro, tempo por seção com `KIT_MARCA(n)`, contadores PCR0/PCR1 do EE, heap, 3 valores
  livres); o `rgmon.irx` (IOP) lê o anel por DMA a cada 50 ms e manda por UDP ao PC; o PC também lê
  memória do EE/IOP (`rgmon.py ler`/`dump`) sem o EE participar. Usa a rede do PS2LINK se ela
  estiver residente; senão carrega ps2dev9 + netman + smap + ps2ip-nm.
  **PS2 real** (cubo do rg_vu1): 1.463 quadros em ~1 min, 0 perdidos; custo **1,9 µs por quadro
  (0,011%)**, pior 18 µs (o quadro que mede o heap). Eventos 6: **PCR0 = falhas de cache de
  instrução, PCR1 = falhas de cache de dados** (leituras não-cacheadas também contam), medido
  com 16 passadas de 64 KB. O PCSX2 não conta falhas de cache (fica 0).
- `exemplo/Makefile`: `.DEFAULT_GOAL := all` (K10: `make` sem alvo só fazia o `audsrv.irx`).
- Revisão da equipe (ChatGPT + Gemini) do 0.7.0, corrigido no mesmo dia: D-cache do `.bss` escrita de
  volta antes de usar o anel não-cacheado; leitura `L` só dentro dos 32 MB da RAM (aceita os
  aliases não-cacheados); registro conferido pela `seq` depois do DMA (sem quadro "rasgado" quando o
  EE dá a volta no anel); telemetria por relógio a cada 50 ms mesmo com comandos chegando; comandos
  só do `ip_pc`; configuração e eventos validados (-4); `KIT_MON_INICIAR` some sem `-DKIT_MONITOR`;
  `heap_total` atualizado; IRX reprovado no teste do FileSiz é apagado (rgmon e audsrv); painel do PC
  ignora pacote truncado/repetido/atrasado e o `dump` usa um socket só e confere o endereço.
  **PS2 real, pelos dois caminhos** (rede do PS2LINK e rede carregada pelo kit depois de reiniciar o
  IOP): 0 quadros perdidos; dump de 256 KB igual ao `.text` do ELF; leitura que passa do fim da RAM
  recusada. Descartado (com prova): "o ps2ip-nm não aceita IP por argumento" — a fonte lê
  `argv[1..3]` e o teste com o IOP reiniciado funcionou.

## 0.6.0 — 02/12/2026 (camada SNES)
- `snes/` nova: abertura, AJUSTES, pendrive/Memory Card/ROM (`files.c`), trapaças,
  reamostragem 32→48 kHz e `compat/ints.h`, tirados do port do Rock n' Roll Racing
  (commit `01c5042`). Prefixo `rnrr_` → `ksnes_`; o que era do jogo virou
  `jogo_snes.h` do port (pastas, nomes/tamanho/CRC da ROM, títulos, ícone).
  `RNRR.ELF` e `RNRR_LOG.ELF` idênticos aos de antes. Ver `snes/README.md`.
- `sincronizar.sh --sem-snes` (ports de PS1). Ports de SNES usam `--sem-ps1`.
- O Super Mario World continua com a camada própria por enquanto (decisão de 02/12).

## Aviso entre agentes — 02/12/2026
- `ferramentas/aviso/post-commit` + `ferramentas/instalar_aviso.sh`: cada commit na
  base e nos ports acrescenta uma linha no mural `PORT RETROGAMES/PS2/MURAL.md`
  (instalado na base, Tekken 3, SOTN, Yu-Gi-Oh, Mario, Rock n' Roll Racing e Digimon).
- `sincronizar.sh --conferir`: quando a cópia de um port está velha, lista os commits
  novos da base desde a cópia (o `check.sh` do port já mostra o que mudou).

## Registro — 02/12/2026
- `ERROS.md`: erros do kit em aberto (K1–K9, vindos da revisão da equipe de
  01/12 e das pendências do PLANO_KIT), corrigidos (com versão e onde foi
  testado) e armadilhas do console. README com a regra de registro: novidade no
  CHANGELOG, erro no ERROS.md, resumo em `_ESTUDO/ESTUDO_KIT_PS2_PORT.md`,
  sincronizar todos os ports. Só documentação.

## 0.5.0 — 02/12/2026 (camada PS1 completa)
- `ps1/` recebe o resto do runtime de PS1 do Tekken 3 V61: GPU→GS
  (`gpu.c`, `gs_render.c`), tela (`video_gs.c`), CD (`cdrom.c`), XA/CD-DA
  (`som.c`), BIOS HLE (`bios_hle.c`), IRQ/timers/DMA (`io.c`), RAM
  (`ram.c`, `janela.h`, `fast_memory.h`), interpretador de overlays
  (`interp.c`, `nativo_overlay.h`), `stubs.c` e `quente.h`.
- O que era do Tekken virou configuração no `jogo.h` do projeto:
  `JOGO_DISCO_NOMES`, `JOGO_DISCO_RESERVA(_PASTA)`, `JOGO_CDDA_NOMES`,
  `JOGO_PC_ESPERA_A/B/C` (além do `JOGO_PAD_VBLANK` que já existia).
- No Tekken o ELF sem depuração continua idêntico.
- Depois (02/12): comentários de `ram.h`, `som.h` e `spu.h` com os caminhos
  novos (`ps1/`, não mais `runtime/` do Tekken). Só comentário.

## 0.4.0 — 02/12/2026 (repositório próprio + camada PS1)
- O kit sai de dentro do Tekken 3 e vira repositório próprio
  (`PORT RETROGAMES/PS2/ps2-port-kit`), com o histórico do `kit/` do Tekken
  (`git subtree split`). Os ports guardam uma cópia em `Codigo/kit`, feita por
  `ferramentas/sincronizar.sh` (com `kit/ORIGEM.txt`); `--conferir` acusa
  cópia editada fora da base.
- `ps1/` (etapa 2 do PLANO_KIT, primeira parte): GTE, MDEC, SPU do PS1,
  controle SIO, memória, código sujo, memory card do PS1, `ram.h`, `io.h`,
  trazidos sem mudança do runtime do Tekken 3 V61. PolyForm Noncommercial.
- Módulos da base PS2 sem mudança em relação ao 0.3.4.

## 0.3.4 — 01/12/2026 (Tekken 3 V61: o que o port do SOTN corrigiu)
- audsrv (IOP), do 0.3.1+sotn: fila com menos de um bloco toca silêncio e não
  anda o cursor de leitura (antes passava do de escrita: som velho e
  `audsrv_available/queued` errados depois de qualquer atraso do EE; no
  console do SOTN, falas e música picotando). 4 bytes sempre livres na fila,
  para escrita == leitura ser só "vazia".
- cartao: `kit_cartao_info()` (do SOTN) diz se o cartão da porta foi trocado
  desde a consulta anterior. O Tekken 3 usa para nunca gravar a imagem de um
  cartão em outro e para ler de novo quando o cartão é trocado ou posto.

## 0.3.3 — 22/11/2026
- controle: analógico. DualShock posto em modo analógico sem trava, uma vez por
  conexão (padSetMainMode assíncrono, só com o controle estável); sticks em
  `lx/ly/rx/ry` e `analogico` no `kit_controle_estado`;
  `kit_controle_stick_direcional()` dá a máscara (ativa em 1) do direcional do
  stick esquerdo. Pedido recusado pela libpad tentado de novo (até 3 vezes);
  pedido refeito depois de DISCONN, FINDPAD ou ERROR.
- cartao (novo): memory card do PS2 por rom0:MCMAN/MCSERV + libmc (combina
  com o rom0:SIO2MAN/PADMAN do controle). Leitura síncrona; gravação em
  etapas, uma por quadro (`kit_cartao_passo`), sem travar o jogo.
- Usado pelo Tekken 3 V59 (stick esquerdo como direcional nos dois controles;
  save do cartão do PS1 no memory card do PS2, com ícone 3D).

## 0.3.2 — 21/11/2026
- ps1spu: memória do PS1 na SPU2 zerada no início (no console vem com lixo; o
  PCSX2 zera); último bloco limitado ao fim; bloco recusado conta em `erros`.
- ps1spu: a espera de uma amostra entre gravações de KON/KOFF vale também entre
  pacotes (o port pode mandar um pacote na hora do KON).
- Usado pelo Tekken 3 V54.

## 0.3.1 — 21/11/2026
- audsrv: `static u16` com valor inicial deixava o FileSiz do IRX não múltiplo
  de 4 e o IOP do console travava ao carregar (o PCSX2 aceita). Inicializado em
  tempo de execução, e o `kit.mk` recusa IRX com FileSiz desalinhado.

## 0.3.0 — 21/11/2026
- SPU do PS1 tocada na SPU2 (`kit_spu1_*` em `kit/som.h`, `iop/audsrv/src/ps1spu.c`):
  o port manda, uma vez por quadro, um pacote com as escritas do jogo nos
  registradores da SPU e as amostras ADPCM; o audsrv aplica no núcleo 0 da SPU2
  (vozes 0-23, memória do PS1 a partir de 0x80000, afinação × 44100/48000) e
  devolve ENDX/ENVX. Servidor RPC próprio (0x8708850) numa thread e fila
  próprias: o SIF RPC aguenta uma chamada em andamento por servidor, e com os
  dois servidores na mesma fila a resposta do PCM se perdia (PCSX2).
- Reverberação ainda não (os registradores ficam guardados no IOP).
- Usado pelo Tekken 3 (V53): efeitos e vozes. Testado no PCSX2; PS2 físico: pendente.

## 0.2.1 — 21/11/2026
Correções achadas na revisão do port do Castlevania SOTN (que copiou o kit 0.2.0) e
conferidas no Tekken 3 (V52):
- diagnóstico: aviso de bytes descartados gravado direto no arquivo (antes ficava
  preso, porque só há perda com o buffer cheio); escrita parcial continua em vez de
  dar erro; erros com o `errno`; caminho do log longo demais recusado.
- armazenamento: `host:`/`hostN:` reconhecido pelo `:` (antes qualquer "host...");
  reset e sincronização do IOP com prazo de 10 s (antes laços sem fim); sem a espera
  de 100 ms depois da última volta de `kit_arm_esperar`.
- controle: `kit_controle_iniciar` chamado de novo não recarrega o PADMAN.
- som: ligação ao servidor RPC do audsrv com prazo de 2 s.
- audsrv (IOP): bloco do reamostrador que passa do fim da fila circular montado
  contíguo (taxas abaixo de 48 kHz liam além do fim; a 48 kHz nada muda); falha da
  thread de reprodução desfaz e devolve erro; `audsrv_quit` permite iniciar de novo;
  `alloc_new_sample` sem memória devolve erro; pacote PCM sem cabeçalho não liga a
  reprodução; faixas do CDDA: a faixa N toca de `tracks[N-1]` a `tracks[N]` (a faixa 1
  não tocava).
- Fica para depois: avanço fracionário do reamostrador (11025 Hz estéreo avança 470
  bytes, meio quadro); IRX lançado de `mc0:`/`hdd0:` (o reset deixa só o USB).
- Testado: PCSX2 (host e USB forçado, música XA a 48 kHz sem faltas). PS2 físico: pendente.

## 0.2.0 — 20/11/2026
- Módulo som (`kit/som.h`): saída PCM pelo audsrv (freesd + audsrv embutidos;
  o audsrv é compilado de `iop/audsrv`, cópia do port SMW PS2 com o volume do
  PCM corrigido). Usado pela música XA do Tekken 3 (V47).
- Envio sem esperar o IOP (`kit_som_concluir` / `kit_som_mandar`, cliente RPC
  próprio com `SIF_RPC_M_NOWAIT`): no PCSX2 o VBlank do Tekken foi de ~210 us
  (2 RPCs que esperam a resposta) para ~19 us.
- Testado: PCSX2 (host e captura do SPU2 em WAV). PS2 físico: pendente.

## 0.1.0 — 15/11/2026
- Primeira versão, extraída do port do Tekken 3 (V17):
  controle (libpad, 2 portas), armazenamento (host:/USB, IRX embutidos,
  espera do pendrive), diagnóstico (log em arquivo, relógio do EE).
- Testado: host (compilação), PCSX2 (caminho USB forçado com FORCAR_IOP).
  PS2 físico: pendente.
