# ps1/ — camada de compatibilidade PS1 (etapa 2 do PLANO_KIT)

O "PS1 em volta do jogo" para ports **recompilados** de PS1 (modelo psxrecomp:
o código do jogo vira C e acessa a memória do PS1 por uma janela na RAM do EE).
Tudo que responde ao jogo como se fosse o hardware do PS1. Veio do Tekken 3 V61
(`ps2/runtime`) sem mudar o comportamento: o ELF do Tekken compilado daqui é
igual, byte a byte, ao de antes (0.4.0 e 0.5.0).

| arquivo | o que faz |
|---|---|
| `ram.c`, `ram.h`, `janela.h`, `fast_memory.h` | RAM de 2 MB + scratchpad numa janela; caminho rápido de memória do código gerado |
| `memory.c`, `memory.h` | leitura/escrita na memória do PS1 (caminho lento, I/O) |
| `codigo.c` | código sujo: grânulos e páginas da RAM reescritos (overlays) |
| `io.c`, `io.h` | IRQ, timers, DMA, orçamento da GPU |
| `gpu.c`, `gpu.h`, `gs_render.c`, `gs_render.h` | GPU do PS1 → GS (VRAM do PS1 no GS) + reserva em software |
| `video_gs.c`, `video_gs.h` | tela: gsKit 640x448, VBlank, mostrar quadro RGB |
| `gte.c`, `gte_regs.h` | GTE (matemática 3D) em C; RTPT usa o multiplicador 1 do EE |
| `mdec.c`, `mdec.h` | MDEC (vídeos STR) em software |
| `cdrom.c`, `cdrom.h` | controlador de CD; lê o `.bin` do jogador (nomes no `jogo.h`) |
| `som.c`, `som.h` | XA e CD-DA (faixa de áudio), tocados pelo `kit/som` |
| `spu.c`, `spu.h` | registradores da SPU do PS1 → SPU2 pelo IOP (`kit_spu1_*`) |
| `pad.c`, `pad.h` | controle do PS1 pela SIO |
| `bios_libc.h` | 0.59.0: heap, textos, memória, números e ordenação da BIOS (incluído pelo `bios_hle.c`) |
| `bios_hle.c`, `bios_hle.h` | BIOS em C (HLE): syscalls, exceções, eventos, VBlank |
| `cartao_ps1.c`, `cartao_ps1.h` | memory card do PS1 imitado (formato .mcr) |
| `interp.c`, `interp.h`, `nativo_overlay.h` | interpretador de overlays + tabela de rotinas de overlay em C |
| `stubs.c` | símbolos do runtime do psxrecomp sem implementação real |
| `exe.c`, `exe.h` | 0.12.0: carrega o PS-X EXE (do disco: `BOOT` do `SYSTEM.CNF`; ou de um arquivo solto) e põe pc/gp/sp na CPU |
| `jogo_ganchos.h` | 0.12.0: o que esta camada chama e o port fornece (lista abaixo), num lugar só |
| `quente.h` | variáveis do desenho fixas no cache de dados do EE (V56) |
| `psyq.c`, `psyq.h` | 0.42.0 (0.43.0: +LIBGTE de matrizes e LIBGPU de primitivas; 0.61.0: +40; 0.62.0: +6; 0.63.0: +2; 0.64.0: +14; 0.65.0: +50): camada Psy-Q nativa (modelo da Mega Man X Collection): funções da biblioteca da Sony em C, por nome, ligadas pelo `tools/psyq.txt` do port (MIT, escrito para o kit) |
| `ferramentas/` | 0.41.0: `transformar_gerado.py`, `nativo.py`, `msx_fonte.py`; 0.42.0: `psyq_lista.py` (gera o `tools/psyq.txt` a partir do rg_psyq); 0.57.0: `nativo_teste.py` (confere no PC cada rotina do `nativo.py` contra a original, com estados sorteados) e `achar_base.py` (endereço de carga de código lido do disco); 0.61.0: `psyq_ia.py` (a IA local rascunha funções Psy-Q e o `psyq_test` decide; ver `PSYQ_IA.md`); 0.68.0: `confere_gerado.py` (o que o gerador deixou de fora), `compara_c_mips.py` (C comum contra o original) e `marcas_montador.py` (versão do ASPSX) |

## Testes (0.19.0)
0.41.0: também os testes de PC que eram iguais nos ports (`ram`, `memory`, `gpu`, `gte`, `mdec`, `revisao*`, `som`,
`cartao`... + `stubs_pc.c`); 0.42.0: `psyq_test.c` (cada função de `psyq.c` contra o código original do jogo).
`testes/`: o GTE, o MDEC e o desenho em software da GPU conferidos no PC contra resultados gravados num PS1 de
verdade (ps1-tests). Ver `testes/README.md`. GTE: 1100/1100 igual.

## O que o projeto (jogo) fornece

- **`jogo.h`** (no include path), com:
  - `JOGO_PAD_VBLANK` — tratador de VBlank da libpad do jogo (obrigatório);
  - `JOGO_DISCO_NOMES` — nomes do `.bin` (faixa de dados) procurados, na ordem (obrigatório);
  - `JOGO_DISCO_RESERVA` + `JOGO_DISCO_RESERVA_PASTA` — último recurso (opcional);
  - `JOGO_CDDA_NOMES` — faixa de áudio (opcional; sem ela o CD-DA toca silêncio);
  - `JOGO_PC_ESPERA_A/B/C` — laço de espera do quadro do jogo (opcional; tempo livre).
  - Exemplo: `ps2/runtime/jogo.h` do Tekken 3.
- `cpu_state.h`, `psx_runtime.h` etc. do runtime do psxrecomp (`REF_INC`).
- As funções de **`jogo_ganchos.h`** (0.12.0; o compilador confere o protótipo):
  - `psx_game_is_function_entry`, `psx_game_text_native_ok` — o despacho do código
    recompilado (no Tekken: `transformar_gerado.py`/despacho);
  - `ps2_despacho_paginas_de_codigo` — refaz as páginas de código depois de um EXE ou
    overlay carregado;
  - `ps2_nat_executar_overlay` + a tabela `ps2_nat_overlays`/`ps2_nat_n_overlays`
    (`nativo_overlay.h`; no Tekken gerados por `tools/nativo.py`, chamada em `nativo_ganchos.c`);
  - `ps2_cartao_vblank`, `ps2_cartao_conferir` — o save no memory card do PS2 (no Tekken:
    `cartao_ps2.c`).
- `main.c`: boot e laço de despacho. O EXE do jogo entra com `ps1_exe_carregar_do_disco`
  (`exe.h`) e `ps1_exe_registradores`; as telas (abertura, AJUSTES, erro de disco) vêm do kit
  (`kit/abertura.h`, `kit/ajustes.h`).

Detalhes de cada `#define` e dos valores do Tekken: comentários no `jogo.h` dele.

## Como usar (Makefile do projeto)

Compilam com as flags e includes **do projeto** (`-O2 -G0`, `cpu_state.h`),
por isso o `kit.mk` não traz regra para eles. A ordem dos `-I` importa: o
runtime do psxrecomp tem `gpu.h`, `cdrom.h`, `bios_hle.h`, `mdec.h`, `spu.h`
com os mesmos nomes, e os daqui têm de vir antes:

```make
KIT_PS1 := ../kit/ps1
EE_INCS = -I../gerado -I$(KIT_PS1) -I$(REF_INC) -Iruntime ...
build/%.o: $(KIT_PS1)/%.c
	$(EE_C_COMPILE) -Werror=undef -MMD -MP -c $< -o $@
```

Modelo completo: `ps2/Makefile` do Tekken 3 (inclui a conferência do
multiplicador 1, que só pode aparecer em `gte.o`).

## Licença

Derivado do runtime do **PSXRecomp** (mstan) e do **Tekken3Recompiled**
(FishB0nes98): **PolyForm Noncommercial 1.0.0**. Só para ports sem fins
comerciais. Não misturar em projeto de licença incompatível (o port do SOTN é
AGPL e **não usa** esta pasta: `sincronizar.sh --sem-ps1`).

Exceção: `psyq.c`, `psyq.h`, `testes/psyq_test.c`, `testes/psyq_entradas.h`, `testes/nativo_test*`, `ferramentas/psyq_lista.py`, `ferramentas/psyq_ia.py`, `ferramentas/nativo_teste.py`, `ferramentas/achar_base.py`, `ferramentas/confere_gerado.py`, `ferramentas/compara_c_mips.py`, `ferramentas/marcas_montador.py` e `testes/c_mips_*` foram escritos para o kit
(sem código do PSXRecomp nem da Sony) e são MIT. `testes/nugget/`, `testes/bios_libc_test.c` e `testes/cd_resposta_test.c` também foram escritos
para o kit. `bios_libc.h` segue em parte os passos da OpenBIOS do nugget (MIT, aviso no próprio arquivo).
