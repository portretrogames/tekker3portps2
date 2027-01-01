# Corte do código gerado (31/12/2026, ramo `rotinas-31-12`)

O gerador lia o executável inteiro como código. Do endereço 800B2000 para cima só há zeros e dados, e ele fazia deles quase
18 mil "funções" que o jogo nunca chama, mas que iam para o ELF e ocupavam memória.

| | antes | depois |
|---|---|---|
| funções geradas | 20.634 | 2.776 |
| entradas no despacho | 22.326 | 21.794 |
| ELF carregado (`size`) | 22.201.924 bytes | 21.640.708 bytes |
| | | **561.216 bytes (548 KB) a menos** |

- **Entrou uma rotina que faltava**: 8004007C, destino da tabela de saltos em 8001A670. Antes caía no interpretador.
- **Como refazer**: `python3 tools/gerar.py` (`--so-ver` só compara). Sem o corte e sem essa entrada ele refaz o `gerado/` em uso
  até a V64, byte a byte: é a prova de que os ajustes são os mesmos.
- **As 532 entradas que saíram do despacho foram conferidas**:
  - 294 abaixo do corte: 201 são textos e tabelas entre 80024140 e 80028B0C; as outras 93 caem dentro de funções que continuam no
    gerado, e nenhuma é destino de chamada no executável.
  - 238 acima do corte: zeros ou dados no executável. As chamadas do jogo para 800B2658 em diante são para código que vem do CD e
    passam pelo laço de despacho do mesmo jeito nas duas versões.
- **Se uma entrada fizesse falta**, o jogo não pararia: o endereço cairia no interpretador, certo mas lento.
- Não corte antes de 800B2000: há código do jogo em 800B0548 a 800B2000.
