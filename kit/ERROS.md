# Erros do ps2-port-kit (em aberto, corrigidos, armadilhas)

**Regra (Guilherme, 02/12/2026):** toda novidade ou erro do kit é registrado AQUI, na base,
no mesmo commit da mudança: novidade no `CHANGELOG.md`, erro neste arquivo (achado, causa,
correção, versão, onde foi testado). Depois, o resumo vai também para
`PORT RETROGAMES/PS2/Playstation 2/_ESTUDO/ESTUDO_KIT_PS2_PORT.md`, e a cópia nos ports é
atualizada com `ferramentas/sincronizar.sh`. Erro que é do jogo (e não do kit) fica no
catálogo do port (no Tekken: `INSTRUÇÕES IA/erros/CATALOGO-DE-ERROS.md`).

Onde foi testado: **host** (gcc no PC), **PCSX2**, **PS2** (console real). O PCSX2 não prova
o console.

## 1. Em aberto

| ID | Módulo | Problema | Situação |
|---|---|---|---|
| K13 | `ferramentas/criador` (`criar.js`, `montar_criador.py`, `modelo.html`) | O criador leva **um ELF só**. O SOTN entrega o `sotn.elf` comprimido (3,3 MB, boot rápido do pendrive) e, ao lado, o `sotn_dados.elf` sem compressão (16,5 MB), de onde relê o `.data` dos overlays. O `nucleo.js` já aceita `extras`, mas o `criar.js` e a página não têm como passar um arquivo do port. | Proposta do SOTN (04/12): `--extra ARQ` no `criar.js` e no `montar_criador.py` (embutido como o ELF), indo para a pasta APPS e a raiz da ISO. Até lá o SOTN usa o ELF sem compressão sozinho (`ferramentas/ps2_criador.sh`): funciona, a página fica com 21 MB e o boot do pendrive é mais lento. |
| K12 | `src/controle.c` (módulos X) | BIOS com `rom0:XSIO2MAN` e sem `rom0:XPADMAN`: o controle para em "XPADMAN falhou" (não dá para cair no `rom0:PADMAN` com o XSIO2MAN carregado). O RnRR antes usava um padman embutido como reserva. | Aberto, sem BIOS conhecida assim (03/12). Se aparecer: embutir o padman do PS2SDK como reserva só com `kit_controle_modulos_x`. |
| K11 | `src/monitor.c` + `iop/rgmon` | Travamento intermitente (1 em ~10 no PS2 real, 03/12) logo depois de o `rgmon.irx` carregar: o EE não chega ao "monitor: ativo" e a tela fica no PS2LINK. | Aberto, intermitente: o laço de diagnóstico com marcas `printf` por passo rodou 10/10 sem travar (03/12) — não reproduziu. Se voltar, rodar com as marcas para ver o passo. |
| K1 | `comum/gs_render.c`, `ps1/gpu.c` | Desenho dentro de uma página usada como textura de 4/8 bits: os pontos desenhados pelo GS não voltam para a textura convertida. | Aberto. O Tekken 3 e os Crash não dependem; outro jogo pode depender. O resto do item antigo foi resolvido: a leitura VRAM→CPU vem do GS (0.69.0). |
| K5 | `ps1/bios_hle.c` | `WaitEvent` de timer/VBlank sem tratador registrado (`SysEnqIntRP`/saída própria) nunca termina. | Aberto. O Tekken não chega lá. Revisão 01/12. A outra metade (ponteiro do scratchpad passado à BIOS caía na RAM baixa) foi corrigida na 0.59.0 (C21). |
| K16 | `ps1/` (BIOS, timers, DMA, CD) | Diferenças do console achadas pelo nugget e deixadas como estão: tabelas do kernel, dispositivos e errno; fonte Kanji (Krom2RawAdd); syscall/instrução reservada para o port; timer 0 em dotclock fixo e sem hblank; bit 10 do modo dos timers; DPCR não segura o canal; restos de MADR/BCR/DICR; CD: INT5 para argumento errado, GetLocL depois da busca, busca além do disco, leitura em faixa de áudio, tempo mecânico encurtado, faixas de disco grande (só uma). | Aberto, sem jogo conhecido que dependa (24/12, host). Lista caso a caso com motivo: `ps1/testes/nugget/nugget_falhas.txt`. |
| K6 | `ps1/mdec.c` | DMA1 cancelado deixa a saída pendente no MDEC; pedido maior que `SAIDA_MAX` perde macroblocos. | Aberto. Revisão 01/12. |
| K7 | `ps1/cdrom.c` | Espera bloqueante (`fileXioWaitAsync(FXIO_WAIT)`) sem prazo: se o IOP parar de responder, o laço fica preso. | Aberto. Revisão 01/12. |
| K8 | `iop/audsrv` | Desde o 0.3.4 até um bloco pode ficar retido na fila (toca silêncio até chegar o bloco inteiro): `audsrv_wait_audio` com tamanho perto da fila inteira pode não voltar. | Aberto. Tekken e SOTN não chamam `audsrv_wait_audio` (usam `audsrv_available`). Revisão 01/12. |
| K14 | Crash 3 (código carregado do disco, interpretador) | Depois do "Novo jogo" a cena do quintal (Coco e o notebook) vai direto ao plano final e para: a fala toca até o fim, o CD fica ocioso, o laço principal roda, mas a cena não passa para a próxima (no mednafen dura ~42 s e segue). Já descartados: dados do CD, som/SPU2, tempo de busca, V48, load delay (0.31), IRQ da SPU, r0, GTE. | Contorno no port (V64, 0.32.0): som e CD parados por 8 s sem o jogador apertar nada → o port aperta triângulo/quadrado/bola/X (um por tentativa); o jogo pula a cena e chega à sala dos portais (testado no PS2, 19/12). **Causa (24/12): a cena só fecha a 30 quadros por segundo.** A câmera anda por quadro e o relógio dos objetos (root counter 2) em tempo real; com quadro lento a cena para, também no jogo original (repetido no PCSX-Redux: 12% a mais de relógio por quadro já basta). Correção: manter os 30 quadros. A V65 (relógio limitado por quadro) sozinha não basta: a 20 quadros a cena para mais adiante, no Aku Aku; o mais provável é a fala, que segue em tempo real (não provado). Manter o V64 como reserva. Nota: `_ESTUDO/estudos/k14-crash3-causa-2026-12-24.md`. |
| K9 | `src/cartao.c` + cartão dos jogos | Cartão trocado no meio de uma gravação em etapas: o kit continua na mesma porta e pode gravar no cartão novo. | Aberto, raro. Vale para o Tekken e o SOTN. Revisão 01/12. |

### K-MEM1 (0.35.1, corrigido) — leitura da ROM da BIOS do PS1 (região) parava o jogo
- **Problema:** Yu-Gi-Oh FM (port de teste do `novo_port_ps1.sh`) voltava ao navegador do PS2 ~2 s depois da abertura.
- **Causa:** o jogo lê 0xBFC7FF52, a letra da região no fim do texto "System ROM Version ..." da BIOS do PS1; o
  `ps1/memory.c` não tinha a ROM no mapa e chamava `abort()`.
- **Correção:** ROM só de leitura com o texto da versão e a região (`PS1_BIOS_REGIAO`, padrão 'A'); o resto lê 0.
  Acesso fora do mapa passa a dizer o endereço antes do `abort()`.
- **Testado:** PCSX2 (tela título a ~57 quadros/s) e **PS2 real** (bancada, 19/12, 75 s: tela título "PUSH START BUTTON").

### Armadilha (19/12/2026) — código gerado gravando no r0
- **Problema:** Crash 2 caía ao entrar na sala dos portais (callback de VSync saltando para 0, ponteiros
  0x0F0F0F0F). **Causa:** `mfc2 zero, $9` (0x80042E08, usado só para esperar a GTE) virava
  `cpu->gpr[0] = gte_read_data(...)`: o r0 ficava com lixo e todo `beqz`/`move ..., zero` errava.
- **Correção:** no port (tools/transformar_gerado.py, V63) toda escrita `cpu->gpr[0] = X;` vira `(void)(X);`.
  Vale para qualquer port: conferir com `grep 'cpu->gpr\[0\] = ' gerado/`.
- **Testado:** PS2 real: o Crash 2 passa da sala dos portais e entra na fase.

### K-BIOS5 (0.30.0, corrigido) — Crash 2 sem controle depois da 0.29.0
- **Problema:** Crash 2 não respondia aos botões na tela título (só demonstrações).
- **Causa:** a 0.29.0 parava de gravar nos buffers do InitPAD depois de qualquer B0:57. O Crash 2 usa a libapi
  antiga: `_patch_pad` também chama o B0:57, mas o jogo continua lendo o controle pelos buffers (0x80069920,
  0x8006996C, 0x22 bytes) que a BIOS enche no VBlank.
- **Correção:** a BIOS só para se o jogo mandar comando de controle pela SIO (`ps2_pad_sio_jogo`).
- **Testado:** PS2 real (bancada): Crash 2 entra em "Novo jogo" e chega à sala dos portais.
- **Engano registrado:** a 0.29.0 dizia que o Crash 2 "parou de cair" com ela: sem controle ele só ficava nas
  demonstrações. A queda continua (C2-1 no port, em aberto): no Crash 2, ao entrar na sala dos portais, rotina em
  assembly de desenho (0x8003CD0C) lê um ponteiro lixo (0x0F0F0F0F). Não depende da BIOS do controle nem de IRQ
  (cai do mesmo jeito com a IRQ adiada fora dessas rotinas).

### K-BIOS4 (0.29.0, corrigido) — BIOS gravava nos buffers da libpad depois do _patch_pad
- **Problema:** Crash 3 parado na tela título (não respondia aos botões).
- **Causa:** a 0.28.0 atualizava os buffers do InitPAD a cada VBlank mesmo depois do `_patch_pad` da libpad
  (que no PS1 desliga a leitura da BIOS): os buffers da libpad eram sobrescritos.
- **Correção:** depois do GetB0Table (B0:57) a BIOS não grava mais nesses buffers.
- **Testado:** PS2 real (bancada).

### K-BIOS3 (0.28.0, corrigido) — controle pela BIOS não existia
- **Problema:** Crash 1 rodava (menu, demonstrações) mas não respondia a nenhum botão.
- **Causa:** a PadInit/PadRead da PsyQ usa B0:15/B0:16 (Crash 1) ou InitPAD/StartPAD (Crash 2): quem lê os
  controles é a BIOS, no VBlank. A BIOS HLE só imitava a SIO (o caminho da libpad do Tekken).
- **Correção:** B0:12-16 e a atualização no VBlank (`bios_pad_vblank`).
- **Testado:** PS2 real (bancada).

### K-BIOS2 (0.27.0, corrigido) — GetB0Table devolvia 0 e a libpad saltava para 0x884
- **Problema:** Crash 2 voltava ao navegador do PS2 no começo (depois de InitPAD/StartPAD).
- **Causa:** `_patch_pad` da libpad (PsyQ) lê `GetB0Table()[0x5B]` e chama base+0x884/0x894 da BIOS; com B0:57
  devolvendo 0, saltava para 0x884 (fora do código: `abort()`).
- **Correção:** tabelas B0/C0 falsas na RAM do kernel e as duas rotinas internas tratadas como "volta".
- **Testado:** PS2 real (bancada).

### K-BIOS1 (0.26.0, corrigido) — BIOS A0:13/14 e libc A0 não implementados
- **Problema:** Crash 1 voltava ao navegador do PS2 logo depois do `CD_sync` (sem mensagem: `abort()` na versão limpa).
- **Causa:** chamada da BIOS não tratada devolve v0 = 0 sem fazer nada. O setjmp (A0:13) não gravava o `jmp_buf`,
  e o `SetCustomExitFromException` ficava com ra = 0: a 1ª IRQ saltava para 0. Depois, memcpy/strcpy/strlen
  (A0:2A/19/1B) vazios davam ponteiro lixo ao alocador do jogo (leitura em 0xFFFFFFEC).
- **Correção:** `ps1/bios_hle.c` implementa setjmp/longjmp e a libc da tabela A0.
- **Testado:** PS2 real (bancada, PS2LINK), Crash 1 chega na abertura. Tekken 3 não usa estas chamadas.
- **Armadilha:** para achar chamada da BIOS que falta, ELF de diagnóstico que imprime cada (tabela, número) a primeira vez.

## 2. Corrigidos

### 01/01/2027 — C37, tabela de quantização fora de ordem no leitor de STR do navegador (0.72.0)
- **`ferramentas/criador/abertura/disco.js`**: a tabela de quantização do MDEC está por posição na imagem e era usada pela ordem de leitura
  (zigue-zague). A imagem saía com uma grade de 8x8 e diferença de até 54 níveis. Agora, contra o ffmpeg: média 0,35, máxima 4,5 (8 quadros).
- Veio do criador do **Yu-Gi-Oh** (v0.3.5, `tools/ps2/creator/abertura/disco.js`, `QUANT[idx]`), onde o erro **continua**: falta corrigir lá.

### 01/01/2027 — C36 e armadilhas do vídeo 640x448 (0.71.0)
- **C36, cor deslocada nos quadros P** (libmpeg do ps2sdk): vetor ímpar negativo arredondado para baixo e 1ª linha do `_MPEG_put_chroma_XY`.
  Achado e corrigido no SOTN; aqui em `comum/libmpeg/`. No Tekken 3 (PCSX2, quadro 539) a diferença máxima para o ffmpeg caiu de 67 para 8.
- **Fim do quadro do MDEC v3 são dez bits 1 (`0x3FF`)**, não `0x1FF` seguido de zero: com o errado o descompactador do Tekken 3 passa do fim,
  escreve na memória e o port salta para endereço inválido alguns segundos depois. Corrigido antes de sair, na `troca_video640.c`.
- **Sem memória, devolver a saída do MDEC mesmo assim**: o jogo espera por ela e, sem resposta, pula o vídeo.
- **Cache do GS menor que a imagem**: a conta por fatias de 64 KB escondia a sobra do fim; o vídeo caía no caminho de 16 bits e ficava 16 linhas
  acima do original. `tela_gs_cache` conta a sobra; conferido no PS2 (mesma linha de início do original).
- **Medir som pela rede com o PC ocupado engana**: `host:` atrasa e o som acumula atraso também no port antigo. Comparar sempre com o anterior.

### 31/12/2026 — erros achados na revisão do kit inteiro (corrigidos na 0.70.0)
Testado em: host (testes novos), PCSX2 e PS2 real (Tekken 3 em luta; os três Crash até o menu).
- **K2, `ps1/io.c`**: timer livre por mais de 126,8 s perdia a conta e podia soltar uma rajada de até 64 IRQs. A base agora anda junto
  em `ps2_timers_poll`. Teste: `revisao_test` (200 s).
- **K3, `ps1/io.c`**: o quadro pulado pelo orçamento jogava fora comandos de estado (E1 a E6) que vinham depois de um desenho no mesmo
  nó. Agora a lista passa inteira e só o desenho é omitido (`ps2_gpu_sem_desenho`). Teste: `gpu_test`.
- **K4, `ps1/io.c`**: a lista grande repetida era pulada mesmo com outro desenho por cima dela (lista curta, GP0 direto, BIOS, DMA em
  bloco). Agora qualquer desenho no meio faz ela sair de novo. Custo medido na luta do Tekken 3: a regra antiga só pularia 1 lista em
  6.000. Teste: `dedup_test`.
- **K15, `ps1/cdrom.c`**: setor XA de som só vai para o som com os bits de áudio **e** de tempo real, como no PS1; com o filtro ligado e
  o XA desligado, ele é descartado. Teste: `revisao_cd_test`.
- **C32, `ps1/gpu.c`**: a cópia de VRAM para VRAM (GP0 80h) ignorava o bit de máscara. Agora passa ponto a ponto quando a máscara
  está ligada. Teste: `gpu_test`.
- **C33, `ps1/memory.c`**: ler a porta de expansão (0x1F000000) parava o jogo; no PS1 sem nada ligado ela lê 1 em todos os bits.
  Escrever nela ou na ROM da BIOS agora é ignorado, como no console. Teste: `memory_test`.
- **C34, `ps1/cdrom.c`**: `Getparam` devolvia zero no lugar do filtro do XA (arquivo e canal). Teste: `revisao_cd_test`.
- **C35, `modelos/port_ps1_recomp`**: port novo saía com letras de lixo nas telas, porque lia a arte nas posições do disco do Yu-Gi-Oh.
  Agora o tema do disco começa desligado (`TEMA_PRONTO`), no visual de estrelas.

### 28/12/2026 — C29: funções de matriz da camada Psy-Q mais lentas que o código recompilado (corrigido na 0.70.0)
- **O quê**: `SetRotMatrix`, `SetLightMatrix`, `SetTransMatrix`, `MulMatrix`, `MulMatrix2`, `ApplyMatrix`, `ApplyRotMatrix`,
  `ApplyRotMatrixLV`, `SquareRoot0`, `get_ce` e `RotTransPersN` gastam mais ciclos em C do que o original recompilado. O resultado é igual.
- **Correção (0.70.0)**: as contas repetidas viraram poucas funções pequenas, com os comandos do GTE já especializados. No PCSX2, na
  mesma luta, as funções usadas gastavam 191,6 µs por passo recompiladas e gastam 110,9 µs em C. Só `MulMatrix2` ficou ~5% atrás.
- **Causa provável**: `gte_write_ctrl`/`gte_write_data` chamadas como função a cada registrador. A corrigir no kit ou tirar da lista.
- **Tamanho**: 0,06 a 0,08 ms por passo da luta do Tekken 3. Medido no PCSX2, não no PS2.
- Medida: `_ESTUDO/estudos/kit065-psyq-tekken3-2026-12-28/`.

### 27/12/2026 — C28: o psyq_test reprovava função certa e não via triângulo de frente (0.65.0)
- **O quê**: `mem2mem`, `ColorMatCol`, `gte_apply_matrixl` e `gte_apply_matrixll` nunca passavam, com qualquer código. As
  `RotAverageNclip*` passariam sem que a parte de frente rodasse uma única vez.
- **Causa**: entradas erradas em `psyq_entradas.h` (contagem negativa vira laço de 4 bilhões; números no lugar de ponteiros) e câmera
  sorteada sem sentido, que joga todo vértice no canto da tela.
- **Correção**: entradas refeitas; metade dos sorteios de números pequenos usa câmera de jogo; a pilha livre recebe lixo; ângulos perto
  das trocas de quadrante, raízes de números de toda grandeza, matrizes com linhas da identidade. Testado em: host.
- **Lição**: função que toda IA erra pode ser erro do teste. Conferir a entrada antes de culpar o modelo.

### 27/12/2026 — C27: o psyq_test parava sozinho e não testava limites (0.64.0)
- **O quê**: com as funções novas na lista, o teste do Tekken 3 abortava sem mensagem no `memset` original (escrita em 0x1F800400).
- **Causa**: ponteiro no scratchpad com até 0x3FF bytes passava do fim dele (o comentário prometia 0x300). O erro já existia; dependia
  da ordem dos sorteios.
- **Correção**: tamanho limitado a 0x2FF. Junto: um em cada quatro números pequenos cai em volta de 0, 512 e 1024, retângulo com lado
  256 e fator de escala 4096 (a `gte_scale_matrix` pula a coluna nesse caso, e isso nunca era testado). Testado em: host.

### 27/12/2026 — C26: o psyq_test não experimentava os casos de borda do bcopy (0.63.0)
- **O quê**: tirar a checagem de origem nula do `bcopy` passava nos 400 sorteios.
- **Causa**: origem e destino vinham sempre de áreas separadas da RAM, nunca nulos nem sobrepostos; e, como o desvio da original pula
  só código que roda nos outros sorteios, o aviso de instrução nunca executada não acusava.
- **Correção**: funções `"qqn"` do `psyq_entradas.h` recebem nulo, sobreposição dos dois lados e scratchpad. O erro plantado agora é
  pego. O `bcopy` do kit já estava certo. Testado em: host.

### 27/12/2026 — C25: o psyq_test aprovava leitura de variável fixa errada (0.62.0)
- **O quê**: a `gte_read_lc` de um modelo local passava nos 400 sorteios, mas devolvia em v0 a palavra 7 da matriz; a original
  devolve a palavra 6. O endereço do Tekken 3, fixo no C, passava até no Yu-Gi-Oh, onde a variável é outra.
- **Causa**: a variável vale zero no executável; ler a palavra ou o endereço errado dava zero do mesmo jeito.
- **Correção**: o teste anota os endereços fixos que a original lê e sorteia o conteúdo deles, um sorteio sim, outro não (só nas funções
  com linha em `psyq_entradas.h`). A função agora é reprovada nos dois jogos e não entrou no kit. Testado em: host.

### 27/12/2026 — C24: o psyq_test aprovava função com erro (0.61.0)
- **Endereço desalinhado passava:** o `fast_memory.h` arredonda o endereço, e um `lw` com deslocamento 14 no lugar de 12 dava o mesmo
  resultado. Agora, no PC, o `psyq.c` para o teste quando isso acontece.
- **Operando trocado passava:** com registradores de 32 bits sorteados a GTE satura quase sempre. Metade dos sorteios das funções com
  linha em `psyq_entradas.h` usa números pequenos.
- **Desvio nunca tomado não aparecia:** o teste avisa quantas instruções da original não rodaram (hoje: 7 do `ClearOTag`, o caminho do printf de depuração e de n = 0).
- As 57 funções antigas seguem iguais às originais. Testado em: host.

### 25/12/2026 — C23: a leitura do GS travava no PS2 real, por dois motivos (0.60.0)
- **O quê**: `gsr_ler`/`gsr_ler_vram` com 8, 16, 56, 72, 120 ou 200 pontos de 16 bits numa linha: "leitura do GS travou".
- **Causa**: o DMA do VIF1 ao contrário só entrega blocos de 8 qwords (128 bytes); o resto fica na FIFO. O PCSX2 não mostra.
- **Correção**: o DMA leva os blocos inteiros e a CPU tira o resto da FIFO. No PS2 real, os 8 tamanhos do `repete_gpu.c` passam.
- **Segundo motivo**: ler logo depois de um desenho grande travava com qualquer tamanho, e a leitura seguinte prendia o DMA para
  sempre. `dmaKit_wait` volta com até 16 qwords ainda na FIFO do GIF; virar o BUSDIR nessa hora prende ali o pedido de leitura
  (GIF_STAT mostrava 13 na fila). Agora espera o FINISH do CSR e a FIFO vazia. Achado no `texture-flip`, nos dois kits.
- **Lição do tempo**: a primeira medida deu 1 ms a mais por quadro na 0.60.0. Era o cache de dados, não o desenho: o teste não
  prendia a pilha nem os dados quentes como o port (`quente.h`). Arrumado, 3,92 ms contra 3,98 ms.

### 25/12/2026 — C22: textura fora do lugar no GS (0.60.0, PCSX2 e PS2 real)
- **Causa 1**: o kit supunha que o PS1 corta a fração do U/V. Ele soma meio texel antes: na foto da VRAM do console
  (ps1-tests, `uv-interpolation`), quadrilátero de 8 pontos com U de 0 a 1 troca no ponto 4. Sem isso a textura de todo
  polígono escalado ou girado saía até 1 texel fora. Contra o desenho em software com a regra do console, 8 quadros de
  luta do Tekken 3: pior quadro com 36.660 pontos mais de 1 degrau diferentes (21% da tela) antes, 860 (0,5%) depois.
- **Causa 2**: textura de 15 bits com U + largura >= 1024 passava dos 14 bits do registrador UV: o sprite virava faixas.
- **Causa 3**: os bits de espelhar do E1 eram ignorados no GS (estava no K1). `texture-flip`: 197.632 pontos diferentes do PS1
  antes, 0 depois.
- **PS2 real** (8 quadros de luta do Tekken 3, contra o software com a regra do PS1): pior quadro com 37.173 pontos mais de
  1 degrau diferentes (21% da tela) no kit antigo, 476 (0,3%) no novo. Contra as fotos do PS1
  (`replay_gpu.sh ps1 --console`), antes e depois: `texture-flip` 197.632 e 0; `texture-overflow` 32.395 e 16.310;
  `uv-interpolation` 25.086 e 9.489; os outros 8 testes iguais (`quad` já era 0).
- **Por que ninguém viu**: os testes contra o console só rodavam no desenho em software, e a imagem errada parece certa.
- **Prevenir**: mexeu em `gs_render.c` ou `gpu.c`, rodar `ps1/testes/replay/replay_gpu.sh ps1` e `confere`.
- **Ainda diferente do PS1**: página de 15 bits lida além da coluna 1023 (lê 64 linhas abaixo); cópia VRAM->VRAM com
  sobreposição (`vram-to-vram-overlap`); traçado das linhas (`lines`); cache da CLUT (`clut-cache`).

### 24/12/2026 — C21: o que os testes do nugget acharam na camada PS1 (0.59.0; casos no host, jogos no PCSX2 e no PS2 real)
- **CD, resposta perdida** (`ps1/cdrom.c`): reconhecer a interrupção apagava a resposta. Jogo que reconhece primeiro e lê depois
  recebia zeros. No console ela fica até a próxima.
- **CD, comando durante a busca**: o INT2 da busca saía antes do INT3 do comando novo, e o jogo recebia a resposta trocada.
  Leitura no meio da busca (o caso do Destruction Derby Raw, segundo o teste) recebia um INT2 que no console não vem.
- **CD, leitura repetida**: o mesmo Setloc + ReadN repetido antes do primeiro setor recomeçava a espera, sem fim.
- **CD, disco maior que o do Tekken 3**: depois do setor 268.934 tudo era lido como zeros, sem erro. Pega jogo com disco de
  mais de 603 MB. Agora vale o tamanho do arquivo, com uma faixa só na tabela.
- **CD, outro comando durante a busca** (Pause, Stop, Init, Play, outra busca): o INT2 da busca não sai mais no lugar do
  INT2 do comando novo. Este ponto veio da revisão, não de um teste gravado no console.
- **CD, motor e BFRD**: depois do Stop o estado ficava com o motor parado mesmo lendo; BFRD ligado antes da leitura não entregava o setor.
- **BIOS** (`ps1/bios_hle.c`, `ps1/bios_libc.h`): faltavam heap, `qsort`, `bsearch`, `strtok`, threads e timers; contagem negativa em
  `memcpy`/`memset`/`bzero` prendia o jogo; ponteiro do scratchpad caía na RAM baixa (metade do K5).
- **Interpretador** (`ps1/interp.c`): LWL/LWR gravavam sem o atraso de carga. Nos executáveis do Tekken 3 e de três Crash não há
  código que leia o registrador logo depois (só dados parecidos com isso). `nativo.py` e o C do psxrecomp seguem sem esse atraso.
- **Timer 2 parado** (`ps1/io.c`) continuava contando na leitura. **Seção crítica** (`ps1/stubs.c`) não mexia no IM2.
- **Como repetir:** `ps1/testes/README.md`, parte do nugget. **Falta:** PCSX2 e PS2 com Tekken 3, Crash 1 a 3 e Yu-Gi-Oh.

### 24/12/2026 — C20: atraso de carga do PS1 (0.58.0, PC e PCSX-Redux)
- **Interpretador** (`ps1/interp.c`): o ponto de atender interrupção, a cada 256 instruções, chamava `ld_aplicar` e a instrução
  seguinte já lia o valor novo. Nos 1.324 casos do teste da AntStation, 16 falhas a menos (68 para 52); as 52 que sobram são
  LWL/LWR, já conhecidas. Nenhum defeito visível foi ligado a isto.
- **Rotina nativa e código recompilado do Tekken 3** (80037500 e 8003772C, ordem dos polígonos de dupla face): o jogo testa t0
  logo depois do `mfc2` que o carrega. O PS1 vê o valor velho, sempre 01000000 (conferido no disco original, no PCSX-Redux), e
  soma o ajuste de profundidade; o port via o MAC0 e subtraía nos polígonos de costas.
- Efeito na tela, medido no disco original com o mesmo quadro desenhado dos dois jeitos: 200 quadros de luta com polígonos nesse caso:
  no máximo 123 pontos trocados de 176.640 (0,07%), quase sempre 11 ou menos ou nenhum, nas bordas de roupa e cabelo; 1 quadro
  fora da conta (12.471 pontos, o chão todo: o quadro saiu em outro campo do vídeo, é tempo e não ordem).
- **Crash 2, conferido em 24/12: não mexer.** 8003E8D4, 8003F980, 800415F8 e 80045894 são `jr ra` logo depois de `lw ra,100(v1)`
  no slot de um `b`. No PS1 o ra velho é a volta do último `jal` do mesmo bloco: o salto repete esse trecho, que só tem cargas,
  e na segunda passagem o ra já é o certo. O port volta direto; registradores e memória terminam iguais (leitura do código).
  No jogo original (PCSX-Redux, 5 demonstrações, começo de Turtle Woods e sala dos portais) nenhum dos 4 rodou. O
  `nativo_teste.py` segue acusando a região 0 do Crash 2 por esses pontos: é esperado.
- **Medir velocidade pela bancada (host:) engana em jogo com música do disco**: o fread do `ps1/cdrom.c` para o jogo ~35 ms por bloco
  de 75 KB; o Tekken 3 ficou a 85% e a 99,7% com `ps2_cdrom_sem_espera = 1`. Ligar essa opção no ELF de medida. No pendrive (fileXio)
  a leitura em sequência já não espera.

### 24/12/2026 — C19: tradutor de rotinas nativas (0.57.0, host)
- **Região com mais de uma faixa caía na faixa seguinte** (`ps1/ferramentas/nativo.py`, `traduzir_regiao`): passar da última
  instrução de uma faixa seguia para a primeira da próxima, em vez de sair para o despacho. Achado pelo teste novo no
  Crash 3 (entrada em 8003A83C, slot de um desvio, que a linha `E` aceita como destino). Não há sinal de que o jogo passe
  por ali: as faixas dos Crash acabam em desvio. Correção: saída explícita no fim de cada faixa.
- **Endereço de carga fixo em 0x80010000** (`nativo.py`, `Rotina`): num jogo que carrega em outro lugar a tradução sairia de
  outras instruções, sem aviso. Agora vale o do cabeçalho do EXE, e endereço fora do executável para com erro. Os quatro
  jogos atuais carregam em 0x80010000: nada muda neles.
- **Endereço do Crash no diagnóstico do modelo** (`modelos/port_ps1_recomp/runtime/main.c`): a linha `DIAG: fps` lia o contador
  de VBlank em 800549F0, que é do Crash, em qualquer jogo. Saiu; entrou a palavra `JOGO_DIAG_ESTADO`.
- **`--id` com número nas 4 primeiras letras** (`novo_port_ps1.sh`, `preencher_modelo.py`): um port novo "re2" ou "ff7" parava na
  etapa do pacote ("iso_id no formato ABCD_000.01"). Agora o código da ISO usa só as letras do `--id`.
- Achado que **não** é erro do kit, para o Tekken 3: em 80037500 e 8003772C o jogo testa o registrador logo depois do
  `mfc2` que o carrega. No PS1 o teste ainda vê o valor velho (atraso de carga); o código recompilado e a rotina nativa
  veem o novo. Pode mudar a ordem de alguns polígonos. Não conferido em imagem.

### 23/12/2026 — C18: o disco e o som paravam o jogo (0.55.0, PS2 real, Crash Collection)
- **Leitura fora da sequência esperada na thread do jogo** (`ps1/cdrom.c`). Cada vez que o jogo mudava de lugar no
  disco, o `ler_setor` pedia 32 setores e esperava: uns 100 ms no USB 1.1, um quadro de 50 ms ou mais na bancada.
  Em jogo que busca pedaços de fase o tempo todo (os três Crash) é uma travadinha a cada pedaço. Correção:
  `ps2_cdrom_sem_espera` (thread de leitura; o setor sai quando os dados chegam). Opção do port; desligada, é o
  comportamento de antes.
- **Pacote de som cheio esperado na thread do jogo** (`ps1/spu.c`, `kit_spu1_esperar`): 14 ms por pacote com
  amostras. Correção: `ps2_spu_sem_espera` (fila de até 8 pacotes, mesma ordem).
- **Medida de cadência feita de dentro do laço de despacho** (era do port, mas a armadilha é geral): a hora da troca
  de quadro era a hora em que o laço olhava a tela. Com chamadas diretas (menos voltas do laço) apareciam pares
  de quadro "longo/curto" que não existiam, e eu os contei como quadros atrasados. Correção: `ps2_gpu_troca_t`
  (a GPU guarda a hora da troca).
- Lição: **nada que espere o IOP pode ficar na thread do jogo**. Para achar quem espera: perfil do kit, linha
  `PERFIL: fora por zona` (0.55.0).

### 23/12/2026 — C17: revisão geral (0.52.0)
- **Criador dos três Crash com os dados do Tekken 3.** O `criador/jogo.js` e o `criador/testar_jogo.js` de cada Crash
  eram cópias do Tekken: tamanhos e CRC das faixas do Tekken e o teste procurando `TEKKEN3\SLUS_004.02`. O criador
  recusava qualquer disco do Crash e o `make test` dos três parava em `ErroDisco OUTRO_JOGO`. Correção: o teste
  passou para o kit (`ferramentas/criador/testar_jogo.js`, lê o `criador.json` e o `jogo.js` do port) e o `jogo.js`
  do Crash aceita qualquer cópia (`T1 = 0`), conferindo pelo SYSTEM.CNF. Lição: arquivo copiado de outro port com
  dado do jogo dentro tem de ser conferido com o disco do jogo novo.
- **`sincronizar.sh --conferir` reprovava por texto.** Uma anotação nova no `ERROS.md` da base (sem mudança de
  código) derrubava o `check.sh` de todos os ports. Agora diferença só em CHANGELOG/ERROS/README da raiz avisa e passa.
- **Acessos sorteados ao hardware do PS1** (`ps1/testes/fuzz_io.c`, ASan + UBSan): 160 milhões de leituras e
  escritas em registradores, comandos de GPU e DMA sem erro de memória. Um DMA sorteado de centenas de MB demora
  minutos (é cópia de verdade, não trava): o teste limita o tamanho do bloco.
- Avisos do `-Wshadow`/`-Wformat` em `ps1/gpu.c`, `ps1/cdrom.c` e `comum/gs_render.c` corrigidos (sem efeito no ELF).

### 17/12/2026 — C16: perfil do EE (0.24.0 → 0.24.1), revisão ChatGPT + Gemini
- `kit_perfil_liga` não conferia o retorno das chamadas ao kernel: com o AddIntcHandler2 recusado, o timer 1 ficava
  ligado sem tratador (o pedido EQUF nunca era limpo). Corrigido na 0.24.1, desfazendo o que já tinha sido criado.
- `perfil_resumo.py` travava esperando o stdin do addr2line quando o log não tinha linhas de balde.
- Achados aceitos só como aviso no `perfil.h`: printf da thread do perfil pode se misturar ao do jogo; baldes não
  são liberados (um perfil por execução). Testado no PCSX2.

| ID | Versão | Módulo | Problema → correção | Testado |
|---|---|---|---|---|
| C16 | 0.56.0 (antes de sair) | `snes/mistura.h` | Contas MMI erradas só no EE: 257 mil erros em 4,9 milhões na primeira versão, 2,1 milhões na segunda; no PC, zero. O GCC do ps2dev (15.2) trata `mode(TI)` (128 bits) como dois registradores de 64: ao carregar, copiar ou guardar o valor em C ele usa `ld`/`move`/`sd`, e a instrução MMI enxerga só a metade de baixo (visto no desmonte: `ld v0`, `ld v1`, `pand ...,v0`). → **Nenhum valor de 128 bits passa pelo C**: o laço inteiro é um `asm` só, com `lq`/`sq` e as constantes montadas lá dentro. Vale para qualquer MMI novo do kit ou dos ports: conferir o desmonte e testar no EE. | PS2 (`snes/testes/teste_ps2.c`: 0 erros em 4,9 milhões) |
| C15 | 0.23.0 | `iop/audsrv/src/ps1spu.c`, `include/kit/som_spu1.h` | O bloco de dados de um pacote kit_spu1 só pode ter até 8 KB (o IOP copia no `trans_buf`); maior, o IOP para o pacote ali, sem contar erro, e o resto (registradores, KON) se perde. Achado ao ligar a SPU2 no SOTN (o primeiro envio mandava 16 KB por bloco). → `KIT_SPU1_DADOS_MAX` no cabeçalho; o SOTN corta os blocos nele. Revisão da 0.23.0: a limpeza da área de eco do núcleo 1 começava em mBASE x 8 (mBASE do libspu como 0xFFFE não é múltiplo de 64: DMA desalinhado) → começa no bloco de 64 bytes; desligar o efeito do núcleo 1 com o bit 2 deixaria a área parada em laço → o bit 2 só liga a entrada molhada do PCM (MMIX). | PCSX2 (SOTN V177–V179, gravando o som) |
| C14 | 0.14.0 | `src/trapacas.c` | K14: o `trapacas_aplica` só servia para a RAM do PS1 (ou a WRAM do SNES) num bloco contíguo; port nativo (SOTN, sotn-decomp em C) não tem onde escrever um `80097BA0 ...`. → `trapacas_aplica_cb(t, ler, escrever, ctx)` (o port traduz o endereço para a variável dele) e `trapacas_confere_cb` (a trapaça com algum endereço desconhecido sai inteira); o `trapacas_aplica(t, ram)` virou o caso da RAM contígua, com o mesmo resultado. | host (`ferramentas/testar_trapacas.c`), EE (compilado sem aviso) |
| C13 | 0.12.0 | `ferramentas/sincronizar.sh` | A base tinha `.equipe/` (revisão da equipe rodada nela) e o `sincronizar.sh --conferir` via diferença com a cópia de todos os ports: o `check.sh` de cada port falhava. `.equipe` e `revisoes` no `FORA`. | host (`--conferir` no Tekken, 03/12) |
| C12 | 0.7.0 | `exemplo/Makefile` | K10: o `kit.mk` entra antes do `all:` e a regra do `audsrv.irx` virava o alvo padrão; `make` sem alvo não gerava o ELF. `.DEFAULT_GOAL := all` (o `rgforge` já fazia `make all`). | host (rgforge novo + compilar, 03/12) |
| C1 | Tekken V61 → kit 0.5.0 | `ps1/gs_render.c` | O autoteste do boot passava 3000 polígonos aleatórios pelo cache de texturas de verdade e descartava a fila sem limpar o estado: fatias "enviadas" sem envio (acerto falso) e `blocos_textura` cheio, anulando a economia da limpeza de tela desde a V29. Estado zerado no fim do autoteste. | PS2 (Tekken V61, pendrive) |
| C2 | Tekken V61 → 0.5.0 | `ps1/bios_hle.c` | Laço da espera do quadro conferia IRQs a cada 256 desvios quando não havia música (até ~0,8 ms de atraso no passo seguinte): agora a cada 4. | PS2 |
| C3 | Tekken V61 → 0.5.0 | `ps1/video_gs.c` | Exibição desligada pelo jogo com o GS = última imagem parada; agora tela preta (também depois de vídeo de 24 bits). | só compilado; a tela preta não foi conferida no console |
| C4 | Tekken V61 → 0.5.0 | `ps1/som.c` | CD-DA reamostrava sem calcular o ganho (mudo antes do 1º XA). | só compilado (o CD-DA tocando não foi conferido de novo) |
| C5 | Tekken V61 → 0.5.0 | `ps1/io.c`, `ps1/cdrom.c`, `ps1/cartao_ps1.c` | Bits 11/12 dos timers em 16 bits; FIFO do CD lida em 16/32 bits; `fileXioRead` que falha não colhe resultado velho; antecipação descartada invalida a posição; limite da transferência do cartão sem estouro; `sync.l` da fila do GS com clobber "memory". | host + PS2 (jogo normal: boot, abertura, luta, save/load) |
| C6 | 0.3.4 (do SOTN) | `iop/audsrv` | Fila com menos de um bloco passava o cursor de leitura do de escrita (som velho, falas e música picotando). Toca silêncio sem andar o cursor; 4 bytes sempre livres. | PS2 (SOTN e Tekken V61) |
| C7 | 0.3.4 (do SOTN) | `src/cartao.c` | `kit_cartao_info()`: o jogo sabe se o cartão foi trocado e nunca grava a imagem de um cartão em outro. | PS2 (SOTN; Tekken V61: save/load) |
| C8 | Tekken V60 | `ps1/spu.c` | `#if` com nome não definido vale 0 sem aviso: o canal da SPU2 nunca ligava (sem efeitos e vozes). Camada PS1 compila com `-Werror=undef`. | PS2 |
| C9 | 0.3.3 | `src/cartao.c` | `mcRename` devolve -1 com o `rom0:MCSERV`: gravação segura por `~NOME` inteiro, apaga e grava `NOME`, apaga o `~`. | PS2 |
| C10 | 0.3.2 | `iop/audsrv/ps1spu.c` | Memória do PS1 na SPU2 com lixo no console (o PCSX2 zera): zerada no início. ENVX de voz recém-ligada lido como 0 (o IOP lê logo depois do KON). | PS2 |
| C11 | 0.2.1 | vários | Achados da revisão do SOTN: log que se perdia com o buffer cheio, `host:` reconhecido pelo `:`, prazos no reset do IOP e no bind do RPC, bloco do reamostrador que passava do fim da fila. | PCSX2 |

Detalhes de cada versão: `CHANGELOG.md`. Histórico anterior ao kit: catálogo de erros do Tekken 3.

## 3. Armadilhas (o PCSX2 perdoa, o console não)

- **Rede do PS2LINK tem poucos sockets livres** (0.7.0, PS2): o `rgmon.irx` com dois sockets não abria o
  segundo; ficou com um socket e uma linha (`select` de 50 ms).
- **`dma_channel_fast_waits` em mais de um canal trava** (03/12, demo do rg_vu1 no PS2): o
  `dma_wait_fast()` só volta quando TODOS os canais marcados terminaram. Marcar só o GIF.
- **Contadores de desempenho no PCSX2**: falhas de cache não contam (ficam 0); medir no console.
- **Textura repetida por mais de 2047 texels num triângulo "risca" no PS2 real** (regra do port do Serious Sam,
  estudo de 15/12; o PCSX2 desenha certo): dividir o triângulo e recentralizar a UV (voltas inteiras da textura)
  ao montar. Feito no conversor de mapas do Skies (17/12, `mapa_ps2.py`, `divide_uv`: 18 e 16 triângulos
  divididos nos mapas A008A e A034H, imagem do PC igual). Não confirmado no console por nós ainda.
- **A bancada (ELF pelo `host:` do ps2link) não carrega o fileXio** (23/12, Crash Collection): `kit_arm_preparar`
  mantém o IOP e o disco é lido por `fread` do stdio, que sempre espera. Tudo o que depende do fileXio (leitura
  sem esperar, pendrive) NÃO é exercitado lá, e tempo de leitura de disco da bancada não vale para o pendrive.
  Forçar o USB (`forcar_usb`) reinicia o IOP e derruba o ps2link: sem log, e só serve com um pendrive com o jogo
  no PS2 da bancada (em 23/12 não havia: tela "JOGO NÃO ENCONTRADO").
- **Timer 1 livre para o perfil** (0.24.0): o `kit/perfil.h` usa o timer 1 e a INTC_TIM1. A ps2sdk usa o
  timer 2/3 para os alarmes; port que usar o timer 1 não pode ligar o perfil.

- **O GCC do EE trunca os literais float em vez de arredondar para o mais próximo** (Skies of Arcadia, 23/12, PCSX2;
  é do compilador, vale no console também): `0.2f` vira 0x3e4ccccc (no PC e nos outros consoles, 0x3e4ccccd) e
  `1.17549435e-38f` (FLT_MIN) vira 0x007fffff, que o EE trata como zero. Quebra comparação exata com valor vindo de
  arquivo e sentinela do tipo FLT_MIN. Escreva o literal um pouco acima do valor exato (`1.1754944e-38f`,
  `0.100000002f`) ou monte pelos bits. Em decomp, procure `== 0.` / `!= 0.` e FLT_MIN logo no começo.

- **Heap até o topo da RAM apaga o PS2LINK e o EE para** (Skies of Arcadia, 23/12, PS2 real; no PCSX2 não acontece):
  com `_heap_size = -1` (padrão do linkfile da ps2sdk) o malloc vai até a pilha, no fim dos 32 MB, mas o PS2LINK da
  bancada (`linkfile.loadhigh`) mora de 0x01EE8000 ao fim. Port que enche a RAM trava sempre no mesmo ponto e nem o
  `ps2client dumpreg` responde. Correção: copiar o linkfile trocando `PROVIDE(_heap_size = -1)` por
  `_heap_size = 0x01ee8000 - _end` (o `-defsym` não vence o PROVIDE) e conferir com `nm`. A pilha padrão (128 KB no topo)
  continua em cima da área do PS2LINK e não deu problema no Skies até o quadro 5700. Vale só para teste por `host:`.

- **Divisão inteira por zero para o jogo no EE** (Skies of Arcadia, 29/12, PCSX2; é do compilador, vale no console): o GCC põe um
  `teq` depois de cada `div`, que vira exceção quando o divisor é zero. No PowerPC (GameCube) e em outras CPUs o jogo original
  passa por isso sem parar e ninguém percebeu. Compile o código do jogo com `-mno-check-zero-division`; o resto (plataforma, kit) pode
  ficar com o teste.

- **Reserva de memória em pedaços grandes gasta mais com buraco do que com dado** (Skies of Arcadia, 29/12, PS2 real): cache de
  texturas em pedaços de 8 KB com texturas de 17 KB; faltava trecho seguido com 0,5 MB livre e sete texturas eram refeitas a cada
  passo (14 ms). Pedaço de 2 KB e juntar os buracos resolveu.

- Memória do GS e da SPU2 vêm com lixo no console (o PCSX2 zera): zerar no início.
- Arredondamento de UV em sprite no GS: amostrar no centro do texel.
- IRX/ELF desalinhado roda no PCSX2 e não no console.
- Teste que passa pelo caminho de verdade (autoteste) tem de devolver o estado ao terminar (C1).
- Número de desempenho só do console: no PCSX2 serve para comparar versões entre si.

- **Imagem lida de volta da VRAM vinha sem o desenho do GS** (camada `ps1/`, kit até a 0.68.0; achado em 31/12/2026, corrigido na
  0.69.0, conferido no PCSX2 e no PS2): a leitura GP0 C0h usava a cópia da RAM, que só tem o que a CPU mandou. Só aparece em jogo que guarda ou
  reaproveita a tela (pausa com fundo, transição, efeito de borrão). Teste: `ps1/testes/replay/leitura_vram.sh`. O render por
  software do Yu-Gi-Oh (`soft_gpu.c`) tem a mesma limitação e só avisa no log.
