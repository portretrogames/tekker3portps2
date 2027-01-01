# Roteiro: port novo de PS1, do disco aos 60 quadros (kit 0.36.0)

Tudo o que o Tekken 3 e os 3 Crash ensinaram, na ordem em que acontece.
Cada passo diz **o que olhar** e **o que fazer**. Detalhes de cada erro: `ERROS.md`.

## 0. Qual caminho? (1 minuto)

| o jogo tem… | caminho | começa por |
|---|---|---|
| só o disco (caso normal) | **recompilação** (psxrecomp + `kit/ps1/`), como Tekken 3 e Crash | `novo_port_ps1.sh` (abaixo) |
| decompilação em C pronta (SOTN, e outros do decomp.dev) | **PsyZ** (`kit/psyz/`), como o SOTN | `psyz/README.md` e o CMake do SOTN |
| motor próprio já reescrito (YGO FM) | SDK do port (`src/pc/sdk`) | — |

Antes de escolher, 2 comandos do `_ESTUDO/estudos/criacoes/` dizem o que o jogo usa da Psy-Q:
`rg_psyq/rodar_tudo.sh` (nomes das funções por assinatura) e `ps1_hal/cobertura.py`
(quanto a PsyZ cobre; só importa no caminho PsyZ).

## 1. Disco → ELF (10–20 min, sem mexer em nada)

```sh
cd "PORT RETROGAMES/PS2/ps2-port-kit"
ferramentas/novo_port_ps1/novo_port_ps1.sh --id spyro --nome "Spyro the Dragon" \
    --imagem "/caminho/Spyro the Dragon (USA).cue"
```

Cria `Playstation 1/<nome>/` com `Codigo/` (git, aviso do MURAL), a cópia do kit, o C gerado,
o projeto PS2 do modelo `modelos/port_ps1_recomp` e `ELF OU ISO TESTE/APPS/<ID>/`.
Se parar numa etapa: corrigir e `--destino "<pasta>" --etapa <etapa>`.

- **Imagem**: `.bin/.cue` de 2352 bytes. `.iso` perde o XA. Áudio no mesmo `.bin` dos dados: separar
  as faixas (o script avisa).
- **"strict falhou"**: normal; refaz sem strict e o que faltar vai para o interpretador do kit.
- **`v_wait`/`VBlank da libpad` "não achado"**: o jogo usa outra versão da Psy-Q. Achar pelo `rg_psyq`
  ou no Ghidra e pôr no `jogo.h` (`JOGO_PAD_VBLANK`) e em `tools/jogo_transformar.py` (VWAIT, V48).

Duas listas saem em `logs/` para consulta (kit 0.68.0), sem parar o port:
- `<id>_disco.txt`: tipo real de cada arquivo, canais de XA e programas com posições do disco escritas dentro. O som se ouve com `xa_disco.py`.
- `<id>_confere_gerado.txt`: rotinas que ficaram para o interpretador. Port que já tem `tools/nativas.txt`: rode de novo com `--nativas`. As que alguém aponta são candidatas a `sementes.txt`, depois de
  lidas no Ghidra. "Provável código sem uso" pode ficar de fora. Muita função "fora do trecho de código" = dados lidos como código:
  `text_size` no `game.toml` corta, mas confira antes uma a uma (o Tekken 3 tem código usado depois do trecho principal).

## 2. Primeiro boot (PCSX2, depois console)

```sh
cd "<pasta>/Codigo/<id>" && rgforge pc <id>.elf --seg 75
```
**Use 75 s ou mais e olhe a foto**: até ~20 s a tela é a abertura do kit (vinheta + Apoie), e o
veredito "TELA: PASSA" só diz que a tela não está preta. Ele também passa com o **navegador do PS2**
(tela "Memory Card"): isso quer dizer que o ELF saiu (19/12: o teste do Yu-Gi-Oh FM deu PASSA assim, e os
PASSA dos Crash em 18/12 eram a tela Apoie).

**Chegou mesmo no jogo?** (kit 0.57) `bash tools/teste_boot.sh` compila o ELF de diagnóstico, roda no PCSX2 e julga pelo
log: `BOOT: VIVO` = o jogo roda e troca de quadro; `BOOT: FALHA` diz o motivo. Para ter `BOOT: PASSA`, defina
`JOGO_DIAG_ESTADO` no `runtime/jogo.h` (a palavra da RAM que muda entre abertura, título e menu; procure no jogo
original, no DuckStation, comparando a RAM nesses momentos) e rode com os valores: `bash tools/teste_boot.sh --estado 1,3`.
No console, o mesmo veredito sai do log do `rgforge console`: `conferir_boot.py <log> --estado 1,3`. A foto continua necessária.

| sintoma no log/tela | causa provável | o que fazer |
|---|---|---|
| "função não achada 0x8xxxxxxx" | função chamada por ponteiro, sem semente | endereço em `<pasta>/sementes.txt`, `--etapa preparar` |
| "MEM: acesso fora do mapa … em xxxxxxxx" no log de diagnóstico | o jogo lê/escreve um endereço que o kit não imita | ver qual é (BIOS ROM `BFC…`, expansão `1F00…`) e imitar em `ps1/memory.c`; ex.: região da BIOS em `BFC7FF52` (Yu-Gi-Oh FM, 0.35.1) |
| volta ao navegador do PS2 logo no começo | chamada da BIOS sem tratamento (`abort()`) | ELF de diagnóstico: `make EE_BIN=diag.elf DIAG_CF=-DPORT_DIAG DIAG_LD="-Wl,--wrap=abort -Wl,--wrap=exit"` (o log do EE sai no PCSX2 com `-logfile`); implementar em `ps1/bios_hle.c` (K-BIOS1/2) |
| `BIOS: B0:5B sem tratamento, devolve 0 (ra=…)` no log de diagnóstico | o jogo chamou uma função da BIOS que o kit não imita (kit 0.49.0; aparece uma vez por função) | se algo falha perto dali, ver no no$psx o que ela faz e implementar em `ps1/bios_hle.c` com teste em `revisao_bios_test.c` |
| menu roda, botões não | controle pela BIOS (B0:12-16, InitPAD/StartPAD) | já no kit desde 0.28–0.30; conferir no log qual caminho o jogo usa (K-BIOS3/4/5) |
| ponteiros 0x0F0F0F0F, salto para 0 | escrita no r0 no código gerado | V63 já está no modelo; conferir `grep 'cpu->gpr\[0\] = ' ../gerado/` |
| cai ao trocar de fase, `$sp` estranho | jogo troca de pilha à mão | `--sem-v56 --refazer-modelo --etapa ps2` |
| "VSync: timeout" | v_wait mais rápido que no PS1 | V48: VWAIT em `tools/jogo_transformar.py` |
| cena com fala para no meio, com o jogo ainda rodando | jogo abaixo da velocidade original (código do overlay no interpretador, por exemplo): câmera por quadro e relógio em tempo real se separam | ver K14; medir os quadros da cena, perfil e região nativa (passo 4) até voltar à velocidade original |

No **console** (sempre, o PCSX2 perdoa): `rgforge console <id>.elf --pasta --seg 75`. Memória do GS/SPU2
vem com lixo, IRX desalinhado só falha lá (`ERROS.md` §3).

## 3. Jogável

- **Controle**: porta 1, digital + analógico esquerdo como direcional (kit).
- **Memory card**: o cartão do PS1 vira a imagem `<ID>.MCR` na pasta `<ID>PS2` do cartão do PS2 (já no modelo).
- **Som**: SPU→SPU2 e XA pelo kit; CD-DA só se o disco tiver a faixa 2 separada.
- **Ícone do save**: o modelo ainda traz o do Tekken (`runtime/cartao_icone.h`); gerar o do jogo com `tools/gerar_icone.py`.

## 3b. Telas e tema do jogo (sempre as telas novas)
As telas do port são as do **Yu-Gi-Oh FM** (`runtime/ajustes.c`, `tema_disco.c`, `trapacas.c`,
copiados de `Yu-Gi-Oh! Forbidden Memories/Codigo/src/ps2/`), ligadas em `runtime/telas.c`. Nunca as antigas (V62).
A ideia é a do Super Mario World: cada port com a arte, a fonte e as caixas do **próprio jogo**, lidas do disco do
jogador na hora (nada do jogo no repositório). Num jogo novo:
1. `tema_disco.c`: troque as posições do `WA_MRG.MRG` pelas da arte deste jogo (fundo, fonte, ícone, moldura)
   e ponha `TEMA_PRONTO` em 1. Até lá as telas saem no visual de estrelas.
   Ache no jogo rodando (VRAM no PCSX2) e no disco; o formato do `TemaDisco` pode mudar com o jogo.
2. `ajustes.c`: os textos com o nome do jogo (título, rodapé, carregando), o desenho da TV e as frases das linhas.
3. `trapacas.c`: as prontas e o `trapacas_padrao` deste jogo (as do Yu-Gi-Oh só valem nele).
4. `traducao.c`: com a tradução pronta, `jogo_traducao_pronta()` = 1 e a linha Idioma passa a mudar o jogo.
Confira pela FOTO (PCSX2 e bancada, ≥ 75 s): o "TELA: PASSA" do rgforge passa até no navegador do PS2.

## 4. 60 quadros (ou o quadro do jogo)

1. **Medir antes**: perfil por amostragem no ELF de diagnóstico (Crash 3: `PORT_DIAG`) ou o monitor do kit
   (`kit/monitor.h`, `ferramentas/rgmon.py`). Número de desempenho só vale do **console**.
2. **Rotinas quentes em C nativo**: endereço `inicio:fim` em `tools/nativas.txt` (uma por linha) →
   `kit/ps1/ferramentas/nativo.py` traduz do EXE (LWL/LWR, GTE). Regiões com saltos internos: linha `R ini:fim,... > entradas`
   (V67 do Crash 3).
   **A região tem de cobrir as rotinas que ela chama o tempo todo** (kit 0.53, Crash 2 e 3): conte as voltas
   do laço de despacho por endereço num trecho pesado (no Crash: `medir/medir.h`, linhas `MEDIR: desp`). Par de
   endereços com a mesma contagem alta = chamada e retorno entre a região e uma rotina de fora: estenda a faixa
   até ela. Duas opções na lista, as duas ligadas nos Crash: `O chamada_direta` (chamada para fora da região
   não volta ao laço de despacho) e `O saltos_conhecidos` (só se entra na região por endereço conhecido; sem
   ela o compilador guarda todo registrador na pilha a cada instrução). Com a segunda, confira no log que nada
   passou a cair no interpretador (salto calculado para o meio de um laço desenrolado: linha `E início:fim`).
   Faixa de zeros do executável dentro da região fica FORA dela: se o jogo copia código para lá, só o código
   gerado confere a RAM antes de rodar.
   No código recompilado, `JALR_DIRETO = True` no `tools/jogo_transformar.py` (kit 0.54) faz o mesmo para as
   chamadas por ponteiro (`jalr`): o alvo roda ali mesmo em vez de passar pelo laço de despacho.
   `JR_LOCAL = True` (kit 0.55) faz o `switch` do jogo (tabela de salto, `jr`) pular direto para o bloco da
   mesma função. Conte as voltas do laço antes e depois (`MEDIR: desp` do `medir.h` do Crash Collection).
   `O tabela_saltos` (kit 0.55) na lista de rotinas troca o `switch` dos saltos por registrador de dentro da
   região por uma tabela; no Crash 3 o `switch` era 22% do tempo da região do desenho.
   **Travadinha a cada pedaço que o jogo busca no disco** (kit 0.55): `ps2_cdrom_sem_espera = 1` e
   `ps2_spu_sem_espera = 1` no começo do `main.c` (o modelo já liga). Sem elas a leitura fora da sequência e o
   pacote de som cheio param o jogo até o IOP responder. Para ver: `q=` baixo só nos blocos com `cd=` maior
   que zero, e `esp=` maior que zero, nas linhas `MEDIR: seg` do `medir.h` do Crash Collection.
   **Confira a tradução antes do console** (kit 0.57): o `make test` roda cada rotina das listas contra a original, com
   milhares de estados sorteados. Leia a porcentagem: instrução não exercitada não foi conferida.
3. **Overlays** (código que o jogo carrega do CD): `tools/nativas_overlay.txt`, senão ficam no interpretador. O endereço de
   carga (kit 0.57): `python3 ../kit/ps1/ferramentas/achar_base.py <disco.bin>` lista os arquivos com código e a base de
   cada um; pedaço sem nome de arquivo: `--lba <setor>`.
4. **Tempo preso ao quadro**: se abaixo de 30/60 fps algo "corre na frente" (Crash 3, V65), prender o relógio
   do jogo ao quadro em `fim(s)` do `tools/jogo_transformar.py`.
5. **Tela**: kit 0.33 já tem dois buffers com troca no VBlank real e 480 linhas (sem rasgo nem tremido).

## 5. Entrega

`bash tools/gerar_elf.sh` → `ELF OU ISO TESTE/APPS/<ID>/` + `Criar_<Id>_PS2.html` (o jogador monta com o disco
dele). Nada da Sony no pacote: `gerado/`, `referencia/`, `.bin` e o EXE ficam fora do git.

## Camada Psy-Q do kit (kit 0.42)

Funções da Psy-Q que o kit já tem em C (`kit/ps1/psyq.c`) rodam nativas no lugar do código recompilado.
Relatório do rg_psyq (`_ESTUDO/estudos/criacoes/rg_psyq`: `rg_psyq.py identificar dados/base_psyq.json <EXE>`)
e depois, na pasta do port:
`python3 ../kit/ps1/ferramentas/psyq_lista.py <EXE> <relatório.csv> -o tools/psyq.txt` — o `make test`
confere cada função contra a original do disco (`psyq_test`).
Função que o kit não tem e pesa no perfil: `psyq_ia.py` rascunha com a IA local (`kit/ps1/ferramentas/PSYQ_IA.md`).

## Melhorou um port? Volte com a melhoria para o modelo

Correção nos motores `ps1/ferramentas/transformar_gerado.py` e `nativo.py` ou nos testes de `ps1/testes/`
vale para todos os ports de uma vez (desde o kit 0.41; depois rodar o `sincronizar.sh` em cada port).
O resto que for genérico (`main.c`…) entra também em
`modelos/port_ps1_recomp/` no mesmo commit do kit, com os nomes do jogo trocados pelos marcadores
`@EXE@ @UP@ @LO@ @NOME@…` (lista em `preencher_modelo.py`). Assim o próximo port já nasce com ela.
