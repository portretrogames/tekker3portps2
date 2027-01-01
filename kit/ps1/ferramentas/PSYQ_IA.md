# IA local (Qwen2.5-Coder, Qwen4, Neutrino-2 e Mistral 5 Nano) no kit: onde usar e onde não usar

Medido em 27/12/2026 no PC do time: RTX 3060 Ti de 8 GB, `qwen2.5-coder:7b` (Q4_K_M), inteiro na placa, 85 tokens/s.
Regra: a resposta do modelo nunca vale sozinha. Só entra no kit o que uma ferramenta confere.

| Tarefa | Resultado | Usar? |
|---|---|---|
| Escrever em C uma função Psy-Q a partir do código MIPS (`psyq_ia.py`, conferida pelo `psyq_test`) | 43 de 83 funções novas passaram; 40 entraram no kit | **sim**, com leitura antes de juntar |
| Resumir log com erro (`triagem`, em `~/.local/bin`) | 10 de 10 apontaram o erro certo; em todos ele era a primeira linha marcada pelo filtro | **sim**, como resumo; o conselho de conserto é genérico |
| Traduzir textos das telas (português para inglês, 36 textos do `ajustes.c`) | cerca de 30 aceitáveis; errou "trapaças" ("glitches"), uma frase saiu sem sentido e 9 passaram do tamanho | só rascunho |
| Dar nome a função desconhecida | 0 de 50 no nome livre; 9 de 50 escolhendo entre 8 (o acaso daria 6) | **não**: usar o `rg_psyq` |

## Onde o `psyq_ia.py` acerta
Funções em linha reta: registradores da GTE, campos de estrutura, primitivas. Quase sempre na 1a tentativa.
Erra em laços e textos (`memset`, `memcpy`, `strcmp`, `memmove`: nenhum passou), em função que lê tabela do executável
(`toupper`, `rcos`) e na maioria das que passam de 60 instruções. `RotMatrix` e as outras quatro de 164 ou 104 instruções não foram tentadas.

## Qual modelo usar (regra do Guilherme, 27/12/2026)
1. **Primeiro o `qwen2.5-coder:7b`** (Ollama), com as 4 tentativas de sempre: é o mais rápido.
2. **Só no que ele errar, o `qwen4`** (Qwen4 35B-A3B): 2 tentativas sem raciocínio e 1 com raciocínio curto. É o padrão de
   `--modelo qwen4`.
   Com o **Ghidra aberto e sem emulador**, `--modelo neutrino` no lugar do qwen4 (28/12/2026; antes: `neutrino liga`).
3. **Segunda passada do `qwen4` com o rascunho do m2c** (`--rascunho`), só no que ele errou (29/12/2026).
4. **No que ainda sobrar, o `mistral`** (Mistral 5 Nano 95B, sempre com raciocínio; 0.66.2). Lento (cerca de 1,5 min por tentativa) e ocupa quase
   toda a RAM: rodar em lote, sem Ghidra nem emulador aberto.
5. **No que sobrar dele, o Claude Code**, que também faz sempre a conferência.

```
psyq_ia.py ... faltam.txt                      # 1o, com o Coder
ollama stop qwen2.5-coder:7b                   # os dois não cabem juntos na placa
qwen4 status && qwen4 liga                     # Ghidra ou emulador aberto: qwen4 leve
psyq_ia.py ... erradas.txt --modelo qwen4      # só as que o Coder errou
psyq_ia.py ... sobraram.txt --modelo qwen4 --rascunho --tentativas 4 --pensa 0     # só as que o qwen4 errou
qwen4 desliga
mistral liga && psyq_ia.py ... restam.txt --modelo mistral ; mistral desliga         # só as que ainda sobraram
```

Base: as mesmas 84 funções (`~/PROJETOS/_TESTES/ia-local`):

| Rodada | Funções | Passaram | Na 1a tentativa | Tempo |
|---|---|---|---|---|
| `qwen2.5-coder:7b`, até 4 tentativas | 84 | 40 | 37 | 15 min |
| `qwen4 leve`, sem raciocínio, 2 tentativas | as 44 que o Coder errou | 15 | 11 | 20 min |
| `qwen4 liga`, sem raciocínio, 2 tentativas | as mesmas 44 | 19 | 15 | 8 min |
| `qwen4`, raciocínio curto, 1 tentativa | as 29 que a rodada leve errou | 7 | 7 | 42 min |

Rodada de 28/12/2026, com o `psyq_test` já mais exigente (as mesmas 44 funções, 2 tentativas sem raciocínio):

| Modelo | Passaram | Na 1a tentativa | Tempo |
|---|---|---|---|
| `qwen4 liga` | 20 | 13 | 7,9 min |
| `neutrino`, modo compacto (o do comando) | 14 | 9 | 8,7 min |
| `neutrino`, modo normal | 15 | 8 | 15,9 min |

**Rascunho do m2c** (29/12/2026, `~/PROJETOS/_TESTES/m2c`; sem raciocínio, uma rodada de cada):

| Rodada | Sem rascunho | Com rascunho |
|---|---|---|
| **Segunda passada**: `qwen4`, as 24 que ele errou em 28/12, 4 tentativas | 3 de 24 | **10 de 24** |
| Primeira passada: `qwen4`, as 44, 3 tentativas (rascunho a partir da 2a) | 23 de 44 | 22 de 44 |
| Coder, as 40 que ele já acertava | 39 de 40 | 35 de 40 |
| Coder, as 44 que ele errou | 0 de 44 | 6 de 44 |

**Mistral 5 Nano 95B** (29/12/2026, `~/PROJETOS/_TESTES/mistral5`; GSQ-RCO IQ2_XXS no Strata, cerca de 45 tokens/s):

| Rodada | Mistral | Qwen4 |
|---|---|---|
| Raciocínio curto, 1 tentativa, as 29 que o qwen4 leve errou | **21 de 29**, 39 min | 7 de 29, 42 min |
| Segunda passada, as 24 que o qwen4 errou em 28/12 | **13 de 24** (1 tentativa com raciocínio, 36 min) | 10 de 24 (`--rascunho`, 4 tentativas) |
| Sem raciocínio, 2 tentativas, as 44 que o Coder errou | 18 de 44 | 20 de 44 |

- As duas listas são de erros do qwen4: a comparação pesa contra ele. Mistral e `--rascunho` se completam: 18 das 24.
- **Varia de uma rodada para outra:** em 22 funções repetidas, 15 certas na primeira e 12 na segunda; 5 mudaram. Repetir vale a pena.
- Sem raciocínio não compensa. Mistral com `--rascunho` não foi medido.
- O m2c vai bem em texto, memória e desvios (`memmove`, `strncpy`, `get_mode`). Não conhece as instruções da GTE: saem como `M2C_ERROR`.
- Ele não substitui o MIPS: o pedido leva os dois. Com o neutrino não foi medido.
- Só o neutrino acertou, sem o qwen4: `ApplyRotMatrixLV`, `SetMulRotMatrix`, `gte_read_lc`, `tolower`. Os dois juntos: 24 de 44.
- Os `--exemplos` têm de ser do mesmo jogo do EXE: com o `psyq.txt` do Tekken 3 e o EXE do SOTN o modelo errou 2 de 2, uma delas (`NormalColorDpq3`) certa na rodada das 44; com EXE e exemplos do Tekken 3, 5 de 5.
- Coder + todas as rodadas do qwen4: **66 de 84**.
- O raciocínio é lento e traz poucas: por isso só na última tentativa.
- Prova do `psyq_ia.py --modelo qwen4` com 5 funções do Tekken 3: 4 de 5 (a `get_tw` ficou de fora).
- O resultado muda com os exemplos do pedido: com os do Yu-Gi-Oh, e não os do Tekken 3, o Coder acertou de primeira 3 funções que
  tinha errado.
- **Segundo lote (0.65.0)**, 48 funções mais difíceis: Coder 5 de 48 (26 min); qwen4 18 das 43 restantes (44 min no modo rápido), 11
  delas só na tentativa com raciocínio. Total 23 de 48. Funções de mais de 100 instruções: 3 de 8.
- Função que as duas IAs erram pode ser erro do teste: ver a linha dela em `psyq_entradas.h` (`ERROS.md` C28).
- `qwen3.5:9b`, `ornith-1.5:9b` e `mimo-v2.6:9b` foram medidos (43, 42 e 40 de 84) e apagados do PC.
- Memória, velocidade com Ghidra e PCSX2 abertos e outros usos do qwen4: `~/PROJETOS/_EQUIPE/LEIA-ME.md`.

## Como usar
1. Pôr os argumentos da função em `testes/psyq_entradas.h`.
2. `psyq_ia.py` (uso no começo do arquivo). As respostas mudam de uma rodada para outra: repetir vale a pena.
3. **Ler o C.** Na primeira leva uma função passou com um deslocamento errado (14 no lugar de 12), que o arredondamento do
   `fast_memory.h` escondia. Na segunda leva (0.62.0, 9 funções de outros modelos) a `gte_read_lc` passou devolvendo o valor errado,
   porque a variável que ela lê é zero no executável. Hoje o teste acusa os dois casos, mas a leitura continua obrigatória.
   Função com endereço do jogo fixo no C não entra assim: o endereço muda de jogo para jogo. No lugar dele, ler o `lui`/`lw` da
   própria original com `fixo(i, j)` do `psyq.c` (0.64.0: `get_cs`, `get_ofs`, `GetDrawEnv`, `RotMatrixX`, `RotMatrixZ`).
4. Juntar em `psyq.c`, `psyq.h` e no `CORPOS` do `psyq_lista.py`, e rodar o `psyq_test` em todos os jogos que têm a função.
