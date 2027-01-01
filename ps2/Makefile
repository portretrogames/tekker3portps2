# Makefile — Tekken 3 PS2 (ps2sdk). Uso no WSL/Linux:
#   export PS2DEV=~/ps2dev/ps2dev PS2SDK=$PS2DEV/ps2sdk
#   export PATH=$PATH:$PS2DEV/bin:$PS2DEV/ee/bin
#   make -j4        -> tekken3.elf
#   make pacote     -> build/pacote/APPS/TEKKEN3 (ELF sem depuração, para o pendrive) + Criar_Tekken3_PS2.html
#   make iso        -> ISO para o OPL com o disco de ../../ROM em "ELF OU ISO TESTE/CD" (teste; nunca publicar)
#   make test       -> testes do runtime no PC (gcc normal)
#
# O código de ../gerado NÃO é editado: o caminho rápido de memória entra
# por "-include $(KIT_PS1)/fast_memory.h" só nesses arquivos.
# Sem PSX_ENABLE_BLOCK_CYCLES (contagem de ciclos) — de propósito.

EE_BIN = tekken3.elf
# Camada PS1 do ps2-port-kit (cópia em ../kit, ver kit/ORIGEM.txt): GTE, MDEC, SPU,
# controle SIO, memória, memory card do PS1. Definida antes das regras (pré-requisitos).
KIT_PS1 := ../kit/ps1
REF_INC = ../referencia/Tekken3Recompiled/psxrecomp/runtime/include
EE_INCS = -I../gerado -I$(KIT_PS1) -I$(REF_INC) -Iruntime -I../kit/include -I$(PS2DEV)/gsKit/include
EE_CFLAGS = -O2 -G0 -DPSX_NO_DEBUG_TOOLS=1 -DPSX_NATIVE_BUILD=1
# kit 0.37.0: IDCT do MDEC com as instruções de 128 bits do EE (kit/ps1/mdec.c; vídeos 3x mais rápidos)
EE_CFLAGS += -DKIT_MDEC_MMI
EE_DBGINFOFLAGS =
EE_WARNFLAGS =

# a quantidade de arquivos muda com o corte do executável (tools/gerar.py)
GAME_SHARDS := $(sort $(wildcard ../gerado/SLUS_004.02_full_*.c))
GAME_SOURCES := $(GAME_SHARDS) ../gerado/SLUS_004.02_dispatch.c
GAME_OBJS := $(patsubst ../gerado/%.c,build/%.o,$(GAME_SOURCES))
# Bibliotecas compartilhadas (../kit): controle, memory card, armazenamento, som
KIT_DIR := ../kit
KIT_BUILD := build
include $(KIT_DIR)/kit.mk
# Rotinas do jogo traduzidas para C nativo (kit/ps1/ferramentas/nativo.py), lidas do .bin
BIN_JOGO ?= Tekken 3 (USA) (Track 1).bin
RUNTIME_OBJS := build/nativo.o build/nativo_ganchos.o build/main.o build/ram.o build/memory.o build/io.o build/gpu.o build/gs_render.o build/video_gs.o build/telas.o build/telas_erro.o build/ajustes.o build/tema_disco.o build/trapacas.o build/traducao.o build/exe.o build/cartao_ps1.o build/cartao_ps2.o build/mdec.o build/cdrom.o build/pad.o $(KIT_OBJS) $(filter-out build/kit_trapacas.o,$(KIT_TELAS_OBJS)) build/interp.o build/codigo.o build/bios_hle.o build/gte.o build/psyq.o build/stubs.o build/som.o build/spu.o
EE_OBJS := $(GAME_OBJS) $(RUNTIME_OBJS)
EE_LDFLAGS += -L$(PS2DEV)/gsKit/lib
# kit 0.71.0: abertura em 640x448 pelo IPU, quando o disco traz o vídeo novo (kit/ps1/video640.h)
EE_CFLAGS += -DKIT_VIDEO640
EE_OBJS += $(KIT_VIDEO640_OBJS)
EE_LIBS += $(KIT_VIDEO640_LIBS)
EE_LIBS += -lgskit -ldmakit $(KIT_LIBS) -ldebug -lm

# Pasta pronta para o pendrive (OPL: mass:/APPS/TEKKEN3/), com o ELF sem as
# informações de depuração. O .bin do jogo NÃO é incluído: o usuário copia o dele.
# V62: pasta e criador pelo criador comum do kit (kit/ferramentas/criador; nomes em criador/criador.json).
CRIADOR := ../kit/ferramentas/criador
VERSAO_T3 = $(shell sed -n 's/^\#define JOGO_VERSAO_NUM *"\(.*\)"/\1/p' runtime/jogo.h)
pacote: all
	@command -v node >/dev/null || { echo "make pacote precisa do Node 20 ou mais novo (criador do kit)"; exit 1; }
	@rm -rf build/pacote && mkdir -p build/pacote
	$(EE_STRIP) -R .pdr -R .comment -R .mdebug.eabi64 -o build/tekken3_sem_compressao.elf $(EE_BIN)
	@# V61: ELF comprimido (lzma, ps2-packer): carrega mais rápido do pendrive
	bash ../kit/ferramentas/comprimir_elf.sh build/tekken3_sem_compressao.elf build/tekken3_comprimido.elf
	node $(CRIADOR)/criar.js --config criador/criador.json --elf build/tekken3_comprimido.elf \
	    --leia-me pacote/LEIA-ME.txt --modo app --destino build/pacote
	cmp pacote/title.cfg build/pacote/APPS/TEKKEN3/title.cfg
	cp build/tekken3_comprimido.elf ../tekken3.elf
	python3 $(CRIADOR)/montar_criador.py --config criador/criador.json --jogo-js criador/jogo.js \
	    --elf build/tekken3_comprimido.elf --leia-me pacote/LEIA-ME.txt --versao $(VERSAO_T3) \
	    --saida build/pacote/Criar_Tekken3_PS2.html
	@echo "Pacote em build/pacote (APPS/TEKKEN3 + Criar_Tekken3_PS2.html); copia do ELF em ../tekken3.elf"

# V62: ISO para o OPL com o disco de ../../ROM (só para teste; a ISO tem o jogo: nunca no git nem no GitHub).
# Sai em "../../ELF OU ISO TESTE/CD/". ISO_DATA fixa a data (mesma ISO byte a byte).
ROM_T3 := ../../ROM
iso: pacote
	node $(CRIADOR)/criar.js --config criador/criador.json --elf build/tekken3_comprimido.elf --modo iso \
	    --destino "../../ELF OU ISO TESTE" $(if $(ISO_DATA),--data $(ISO_DATA)) --jogo-js criador/jogo.js \
	    "$(ROM_T3)/Tekken 3 (USA) (Track 1).bin" "$(ROM_T3)/Tekken 3 (USA) (Track 2).bin"

.DEFAULT_GOAL := all
all: $(EE_BIN) build/mult1_ok

# V60: o RTPT ($(KIT_PS1)/gte.c, prod3_par/mul32_par) usa o multiplicador 1 do EE
# (HI1/LO1) sem que o GCC saiba. Se outra parte do ELF passar a usar o
# multiplicador 1 (outro compilador, biblioteca nova), o build para aqui.
EE_OBJDUMP ?= mips64r5900el-ps2-elf-objdump
# instruções que escrevem em HI1/LO1 (as que só leem, como PMFHL, não atrapalham)
MULT1_RE := [[:space:]](mult1|multu1|madd1|maddu1|div1|divu1|mthi1|mtlo1|mfhi1|mflo1|pmthl\.[a-z]+|pmultu?[wh]|pmaddu?[wh]|pmsubu?[wh]|phm(ad|sb)h|pdiv(u?w|bw))[[:space:]]
build/mult1_ok: $(EE_BIN) build/gte.o build/mdec.o
	@rm -f $@; \
	 $(EE_OBJDUMP) -d $(EE_BIN) > $@.elf.txt && { $(EE_OBJDUMP) -d build/gte.o; $(EE_OBJDUMP) -d build/mdec.o; } > $@.gte.txt || \
	   { echo "erro: $(EE_OBJDUMP) falhou (conferência do multiplicador 1)"; rm -f $@.*.txt; exit 1; }; \
	 n_elf=$$(grep -cE '$(MULT1_RE)' $@.elf.txt); n_gte=$$(grep -cE '$(MULT1_RE)' $@.gte.txt); \
	 rm -f $@.elf.txt $@.gte.txt; \
	 if [ "$$n_gte" -eq 0 ]; then \
	   echo "erro: nenhuma instrução do multiplicador 1 em gte.o (a conferência não achou o que procura)"; exit 1; fi; \
	 if [ "$$n_elf" != "$$n_gte" ]; then \
	   echo "erro: o multiplicador 1 do EE aparece fora de gte.o e mdec.o ($$n_elf no ELF, $$n_gte nos dois): ver gte.c, prod3_par"; \
	   exit 1; fi; \
	 echo "mult1: só em gte.o e mdec.o ($$n_gte instruções)" > $@

include $(PS2SDK)/samples/Makefile.pref
include $(PS2SDK)/samples/Makefile.eeglobal

# Cópia do código gerado com os ajustes do kit (ps1/ferramentas/transformar_gerado.py;
# o que é do jogo fica em tools/jogo_transformar.py)
# (gerado/ não é editado).
build/r/%.c: ../gerado/%.c $(KIT_PS1)/ferramentas/transformar_gerado.py tools/jogo_transformar.py tools/nativas.txt $(wildcard tools/psyq.txt)
	@mkdir -p $(@D)
	python3 $(KIT_PS1)/ferramentas/transformar_gerado.py $< $@ tools

build/r/nativo.c: $(KIT_PS1)/ferramentas/nativo.py $(KIT_PS1)/ferramentas/soma_codigo.py tools/nativas.txt tools/nativas_overlay.txt $(KIT_PS1)/gte_regs.h
	@mkdir -p build/r
	python3 $(KIT_PS1)/ferramentas/nativo.py "$(BIN_JOGO)" $@ tools/nativas.txt tools/nativas_overlay.txt

build/nativo.o: build/r/nativo.c $(KIT_PS1)/fast_memory.h $(KIT_PS1)/janela.h $(KIT_PS1)/gte_regs.h $(KIT_PS1)/ram.h $(KIT_PS1)/nativo_overlay.h
	$(EE_C_COMPILE) -c $< -o $@

build/r/SLUS_004.02_decls.h: ../gerado/SLUS_004.02_decls.h $(KIT_PS1)/ferramentas/transformar_gerado.py tools/jogo_transformar.py
	@mkdir -p build/r
	python3 $(KIT_PS1)/ferramentas/transformar_gerado.py $< $@ tools

build/%.o: build/r/%.c build/r/SLUS_004.02_decls.h $(KIT_PS1)/fast_memory.h $(KIT_PS1)/janela.h $(KIT_PS1)/ram.h
	@mkdir -p $(@D)
	$(EE_C_COMPILE) -O2 -MMD -MP -DPS2_GENERATED_FAST_MEMORY=1 -include $(KIT_PS1)/fast_memory.h -c $< -o $@

# -Werror=undef: um #if com nome não definido vale 0 sem aviso. Na limpeza da V60
# isso desligou os efeitos e as vozes (PS2_SPU2_LIGADA apagado, #if ficou): agora para o build.
build/%.o: runtime/%.c $(KIT_PS1)/ram.h $(KIT_PS1)/memory.h $(KIT_PS1)/io.h $(KIT_PS1)/mdec.h $(KIT_PS1)/bios_hle.h $(KIT_PS1)/cdrom.h $(KIT_PS1)/pad.h $(KIT_PS1)/interp.h Makefile
	@mkdir -p $(@D)
	$(EE_C_COMPILE) -Werror=undef -MMD -MP -c $< -o $@

# mesma regra para a camada PS1 do kit
build/%.o: $(KIT_PS1)/%.c $(KIT_PS1)/ram.h $(KIT_PS1)/memory.h $(KIT_PS1)/io.h $(KIT_PS1)/mdec.h $(KIT_PS1)/bios_hle.h $(KIT_PS1)/cdrom.h $(KIT_PS1)/pad.h $(KIT_PS1)/interp.h Makefile
	@mkdir -p $(@D)
	$(EE_C_COMPILE) -Werror=undef -MMD -MP -c $< -o $@

.PRECIOUS: build/r/%.c

# Dependências geradas pelo compilador (-MMD): qualquer header alterado
# recompila quem o usa (achado F8 da revisão técnica).
-include $(EE_OBJS:.o=.d)

# Símbolos do runtime que os testes não compilam junto (g_ps2_tmr_servindo,
# g_cod_ver...): definições fracas, ver kit/ps1/testes/stubs_pc.c.
TEST_STUBS := $(KIT_PS1)/testes/stubs_pc.c
# V62: a camada PS1 que os testes no PC compilam juntos (antes repetida em cada linha)
PS1_PC := $(KIT_PS1)/ram.c $(KIT_PS1)/codigo.c $(KIT_PS1)/memory.c $(KIT_PS1)/io.c $(KIT_PS1)/gpu.c $(KIT_PS1)/mdec.c $(KIT_PS1)/cdrom.c $(KIT_PS1)/pad.c

TK_BIN := ../../ROM/Tekken 3 (USA) (Track 1).bin

test:
	@mkdir -p build/tests
	gcc -std=c99 -I$(KIT_PS1) -Wall -Wextra -Werror $(KIT_PS1)/ram.c $(KIT_PS1)/codigo.c $(KIT_PS1)/testes/ram_test.c -o build/tests/ram_test
	build/tests/ram_test
	gcc -std=c99 -Wall -Wextra -Werror -DPSX_NO_DEBUG_TOOLS=1 -DPSX_NATIVE_BUILD=1 -I$(KIT_PS1) -I$(REF_INC) -Iruntime \
	    $(PS1_PC) $(KIT_PS1)/testes/memory_test.c $(TEST_STUBS) -o build/tests/memory_test
	build/tests/memory_test
	gcc -std=c99 -Wall -Wextra -Werror -DPSX_NO_DEBUG_TOOLS=1 -DPSX_NATIVE_BUILD=1 -I$(KIT_PS1) -I$(REF_INC) -Iruntime \
	    $(PS1_PC) $(KIT_PS1)/testes/fast_memory_test.c $(TEST_STUBS) -o build/tests/fast_memory_test
	build/tests/fast_memory_test
	gcc -std=c99 -Wall -Wextra -Werror -DPS2_LOAD_COMPACTO=0 -DPSX_NO_DEBUG_TOOLS=1 -DPSX_NATIVE_BUILD=1 -I$(KIT_PS1) -I$(REF_INC) -Iruntime \
	    $(PS1_PC) $(KIT_PS1)/testes/fast_memory_test.c $(TEST_STUBS) -o build/tests/fast_memory_test_inline
	build/tests/fast_memory_test_inline
	gcc -std=c99 -Wall -Wextra -Werror -fsyntax-only -DPS2_GENERATED_FAST_MEMORY=1 -DPSX_NO_DEBUG_TOOLS=1 -DPSX_NATIVE_BUILD=1 \
	    -I$(KIT_PS1) -I$(REF_INC) -Iruntime -include $(KIT_PS1)/fast_memory.h $(KIT_PS1)/testes/fast_memory_gerado_test.c
	gcc -std=c99 -Wall -Wextra -Werror -I$(KIT_PS1) -I$(REF_INC) $(KIT_PS1)/gte.c $(KIT_PS1)/testes/gte_test.c -o build/tests/gte_test
	build/tests/gte_test
	gcc -std=c99 -I$(KIT_PS1) -Wall -Wextra -Werror $(KIT_PS1)/gpu.c $(KIT_PS1)/testes/gpu_test.c -o build/tests/gpu_test
	build/tests/gpu_test
	gcc -std=c99 -D_DEFAULT_SOURCE -Wall -Wextra -Werror -I$(KIT_PS1) -Iruntime $(KIT_PS1)/mdec.c $(KIT_PS1)/ram.c $(KIT_PS1)/codigo.c $(KIT_PS1)/testes/mdec_test.c -lm -o build/tests/mdec_test
	build/tests/mdec_test
	gcc -std=c99 -Wall -Wextra -Werror -Dclock=relogio_teste -DPSX_NO_DEBUG_TOOLS=1 -DPSX_NATIVE_BUILD=1 -I$(KIT_PS1) -I$(REF_INC) -Iruntime \
	    $(KIT_PS1)/testes/revisao_test.c $(KIT_PS1)/ram.c $(KIT_PS1)/codigo.c $(KIT_PS1)/memory.c $(KIT_PS1)/io.c $(KIT_PS1)/gpu.c \
	    $(KIT_PS1)/mdec.c $(KIT_PS1)/cdrom.c $(KIT_PS1)/pad.c $(KIT_PS1)/bios_hle.c $(KIT_PS1)/cartao_ps1.c $(TEST_STUBS) -o build/tests/revisao_test
	build/tests/revisao_test
	@# kit 0.52.0: acessos sorteados ao hardware do PS1, com ASan e UBSan
	gcc -std=c99 -O1 -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=undefined -Dclock=relogio_teste -DPSX_NO_DEBUG_TOOLS=1 -DPSX_NATIVE_BUILD=1 -I$(KIT_PS1) -I$(REF_INC) -Iruntime \
	    $(KIT_PS1)/testes/fuzz_io.c $(KIT_PS1)/ram.c $(KIT_PS1)/codigo.c $(KIT_PS1)/memory.c $(KIT_PS1)/io.c $(KIT_PS1)/gpu.c \
	    $(KIT_PS1)/mdec.c $(KIT_PS1)/cdrom.c $(KIT_PS1)/pad.c $(KIT_PS1)/bios_hle.c $(KIT_PS1)/cartao_ps1.c $(TEST_STUBS) -o build/tests/fuzz_io
	build/tests/fuzz_io 1 300000 && build/tests/fuzz_io 2 300000
	gcc -std=c99 -Wall -Wextra -Werror -I$(KIT_PS1) -Iruntime $(KIT_PS1)/testes/revisao_cd_test.c $(KIT_PS1)/ram.c $(KIT_PS1)/codigo.c $(TEST_STUBS) -o build/tests/revisao_cd_test
	build/tests/revisao_cd_test
	gcc -std=c99 -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=undefined -I$(KIT_PS1) -Iruntime $(KIT_PS1)/testes/cd_bfrd_test.c $(TEST_STUBS) -o build/tests/cd_bfrd_test
	build/tests/cd_bfrd_test
	gcc -std=c99 -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=undefined -ffunction-sections -fdata-sections -Wl,--gc-sections \
	    -I$(KIT_PS1) -I$(REF_INC) -Iruntime $(KIT_PS1)/testes/dma_ciclo_test.c $(TEST_STUBS) -o build/tests/dma_ciclo_test
	build/tests/dma_ciclo_test > /dev/null
	gcc -std=c99 -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=undefined -ffunction-sections -fdata-sections -Wl,--gc-sections \
	    -I$(KIT_PS1) -I$(REF_INC) -Iruntime $(KIT_PS1)/testes/dedup_test.c $(TEST_STUBS) -o build/tests/dedup_test
	build/tests/dedup_test
	gcc -std=c99 -Wall -Wextra -Werror -DPSX_NO_DEBUG_TOOLS=1 -DPSX_NATIVE_BUILD=1 -I$(KIT_PS1) -I$(REF_INC) -Iruntime \
	    $(KIT_PS1)/testes/revisao_bios_test.c $(KIT_PS1)/ram.c $(KIT_PS1)/codigo.c $(KIT_PS1)/io.c $(KIT_PS1)/gpu.c $(KIT_PS1)/mdec.c \
	    $(KIT_PS1)/cdrom.c $(KIT_PS1)/pad.c $(KIT_PS1)/cartao_ps1.c $(TEST_STUBS) -o build/tests/revisao_bios_test
	build/tests/revisao_bios_test
	gcc -std=c99 -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=undefined $(KIT_PS1)/testes/cache_paginas_test.c -o build/tests/cache_paginas_test
	build/tests/cache_paginas_test
	gcc -std=c99 -D_DEFAULT_SOURCE -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=undefined \
	    -Dclock=relogio_teste -DPSX_NO_DEBUG_TOOLS=1 -DPSX_NATIVE_BUILD=1 -I$(KIT_PS1) -I$(REF_INC) -Iruntime \
	    $(KIT_PS1)/testes/pad_espera_test.c $(PS1_PC) $(TEST_STUBS) -o build/tests/pad_espera_test
	build/tests/pad_espera_test > build/tests/pad_espera_test.txt
	tail -1 build/tests/pad_espera_test.txt
	gcc -std=c99 -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=undefined -I$(KIT_PS1) -Iruntime \
	    $(KIT_PS1)/testes/som_test.c $(KIT_PS1)/spu.c $(KIT_PS1)/ram.c $(KIT_PS1)/codigo.c -lm -o build/tests/som_test
	build/tests/som_test
	python3 $(KIT_PS1)/ferramentas/msx_fonte.py $(PS2SDK)/ee/lib/libdebug.a $(PS2DEV)/ee/bin/mips64r5900el-ps2-elf-objcopy build/tests/msx_fonte.h
	gcc -std=c99 -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=undefined -I$(KIT_PS1) -Iruntime -Ibuild/tests \
	    -I../kit/include -I../kit/src tests/telas_test.c ../kit/src/abertura.c ../kit/src/ajustes.c ../kit/src/trapacas.c \
	    ../kit/src/logo3d.c -lm -o build/tests/telas_test
	build/tests/telas_test
	@# telas novas (tema do Tekken 3 tirado do disco): desenha as 9 telas no PC
	gcc -std=c99 -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=undefined -Iruntime \
	    tests/telas_pc.c runtime/ajustes.c runtime/tema_disco.c runtime/trapacas.c -lm -o build/tests/telas_pc
	@mkdir -p build/tests/telas
	@if [ -f "$(TK_BIN)" ]; then build/tests/telas_pc "$(TK_BIN)" build/tests/telas/; else echo "(sem o disco: telas_pc só compilado)"; fi
	gcc -std=c99 -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=undefined -I$(KIT_PS1) -Iruntime \
	    $(KIT_PS1)/testes/cartao_test.c $(KIT_PS1)/cartao_ps1.c -o build/tests/cartao_test
	build/tests/cartao_test
	@# kit 0.42: camada Psy-Q nativa (kit/ps1/psyq.c) contra o código original do jogo (tools/psyq.txt)
	python3 $(KIT_PS1)/ferramentas/psyq_lista.py --exe "$(BIN_JOGO)" -o build/tests/jogo.exe
	gcc -std=c99 -O1 -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=undefined \
	    -DPSX_NO_DEBUG_TOOLS=1 -DPSX_NATIVE_BUILD=1 -I$(KIT_PS1) -I$(REF_INC) -Iruntime \
	    $(PS1_PC) $(KIT_PS1)/gte.c $(KIT_PS1)/psyq.c $(KIT_PS1)/testes/psyq_test.c $(TEST_STUBS) -o build/tests/psyq_test
	build/tests/psyq_test build/tests/jogo.exe tools/psyq.txt
	@# overlay nativo: a soma que substitui a cópia do código do jogo no ELF (kit/ps1/soma_codigo.h)
	python3 $(KIT_PS1)/ferramentas/nativo.py "$(BIN_JOGO)" build/tests/nativo.c tools/nativas.txt tools/nativas_overlay.txt --codigos build/tests/nativo_codigos.c
	gcc -std=gnu99 -O1 -w -fwrapv -fno-strict-aliasing -fsanitize=address,undefined -fno-sanitize-recover=undefined -DCODIGOS='"$(CURDIR)/build/tests/nativo_codigos.c"' \
	    -DPSX_NO_DEBUG_TOOLS=1 -DPSX_NATIVE_BUILD=1 -I$(KIT_PS1) -I$(REF_INC) -Iruntime \
	    $(PS1_PC) $(KIT_PS1)/gte.c build/tests/nativo.c $(KIT_PS1)/testes/nativa_overlay_test.c $(TEST_STUBS) -o build/tests/nativa_overlay_test
	build/tests/nativa_overlay_test
	@# soma_codigo.h: a conta do C é a mesma do Python e recusa trocas
	python3 $(KIT_PS1)/testes/soma_codigo_casos.py > build/tests/soma_codigo_casos.h
	gcc -std=c99 -O1 -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=undefined -I$(KIT_PS1) -Ibuild/tests $(KIT_PS1)/testes/soma_codigo_test.c -o build/tests/soma_codigo_test
	build/tests/soma_codigo_test
	gcc -std=c99 -fsanitize=undefined -fno-sanitize-recover=all -I$(KIT_PS1) -I$(REF_INC) $(KIT_PS1)/gte.c $(KIT_PS1)/testes/gte_test.c -o build/tests/gte_ubsan
	build/tests/gte_ubsan > /dev/null
	@# criador do navegador (núcleo em JS); com o disco em ../../ROM confere o jogo de verdade
	@if command -v node >/dev/null; then node ../kit/ferramentas/criador/testar_jogo.js criador ../../ROM/*.bin && node ../kit/ferramentas/criador/testar.js && node ../kit/ferramentas/criador/testar_abertura.js; else echo "(sem node: teste do criador pulado)"; fi
	@echo "Testes OK"

clean:
	rm -rf build $(EE_BIN)

FORCE:

.PHONY: all test clean FORCE pacote iso
