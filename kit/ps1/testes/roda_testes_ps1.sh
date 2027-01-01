#!/bin/bash
# roda_testes_ps1.sh — confere o kit/ps1 no PC contra um PS1 DE VERDADE, com os resultados gravados em console pelo
# ps1-tests (JaCzekanski, MIT). kit 0.18.0, 04/12/2026. Pasta de trabalho: $PS1_TESTES (padrão
# ~/PROJETOS/_TESTES/ps1-testes), fora dos repositórios. Na primeira vez baixa o ps1-tests e a PSn00bSDK (só os
# cabeçalhos de tipos e macros da GPU, MPL) em ref/.
#   GTE : gte_fuzz_kit — 1100 comandos (22 tipos x 50) com os 64 registradores lidos de um console
#   MDEC: mdec_kit + compara_mdec.py — blocos 4/8 bits (psx.log) e quadro 320x240 em 15/24 bits (vram*.png);
#         roda duas vezes: o kit como é e com -DKIT_MDEC_FIM_63 -DKIT_MDEC_ARREDONDA (o jeito do console)
#   GPU : gpu_pc/roda_gpu.sh — os testes gpu/ que têm a foto da VRAM do console, no desenho em SOFTWARE do kit
#         (no PS2 o kit desenha pelo GS, gs_render.c: aquele caminho só se confere na bancada)
# Precisa: gcc/g++, git, python3 com numpy e PIL. Sai com 1 se algo diferir do console.
set -uo pipefail
K=$(cd "$(dirname "$0")/.." && pwd)                       # kit/ps1
W=$(realpath -m "${PS1_TESTES:-$HOME/PROJETOS/_TESTES/ps1-testes}")
RT=${PSXRECOMP_INC:?defina PSXRECOMP_INC = a pasta include do runtime do psxrecomp do port (tem cpu_state.h)}
JOGO_INC=${JOGO_INC:?defina JOGO_INC = a pasta com o jogo.h do port (ex.: Tekken: ps2/runtime)}
mkdir -p "$W/ref" "$W/bin" "$W/saida"
[ -d "$W/ref/ps1-tests" ] || git clone -q --depth 1 https://github.com/JaCzekanski/ps1-tests "$W/ref/ps1-tests"
[ -d "$W/ref/psn00bsdk" ] || git clone -q --depth 1 https://github.com/Lameguy64/PSn00bSDK "$W/ref/psn00bsdk"
R=$W/ref/ps1-tests
ruim=0

echo "== GTE (gte-fuzz, gravado num console)"
gcc -std=gnu11 -O2 -I"$K" -I"$RT" "$K/gte.c" "$K/testes/gte_fuzz_kit.c" -o "$W/bin/gte_fuzz_kit" &&
  "$W/bin/gte_fuzz_kit" "$R/gte-fuzz/gte_valid_0xc0ffee_50.log" | grep -E "^==|difere|registradores" || ruim=1

for modo in "" "-DKIT_MDEC_FIM_63 -DKIT_MDEC_ARREDONDA"; do
  echo "== MDEC ${modo:-(o kit como é)}"
  # shellcheck disable=SC2086
  gcc -std=gnu11 -O2 -D_DEFAULT_SOURCE $modo -I"$K" -I"$JOGO_INC" "$K/mdec.c" "$K/ram.c" "$K/codigo.c" \
      "$K/testes/mdec_kit.c" -lm -o "$W/bin/mdec_kit" && "$W/bin/mdec_kit" "$R" "$W/saida" > /dev/null &&
    python3 "$K/testes/compara_mdec.py" "$R" "$W/saida" || ruim=1
done

echo "== GPU (desenho em software do kit x foto da VRAM do console)"
PS1_TESTES="$W" "$K/testes/gpu_pc/roda_gpu.sh" || ruim=1
exit $ruim
