#!/bin/bash
# roda_gpu.sh: os testes gpu/ do ps1-tests que têm a foto da VRAM de um PS1 de verdade (vram.png), rodados no
# kit/ps1/gpu.c (desenho em software) pelo shim.c, e a comparação (compara_gpu.py). Pasta de trabalho:
# $PS1_TESTES (padrão ~/PROJETOS/_TESTES/ps1-testes); ref/ps1-tests e ref/psn00bsdk vêm do preparar.sh.
# uso: roda_gpu.sh [teste ...]   (sem nome: todos os que têm vram.png)
set -uo pipefail
G=$(cd "$(dirname "$0")" && pwd)
K=$(cd "$G/../.." && pwd)                         # kit/ps1
W=$(realpath -m "${PS1_TESTES:-$HOME/PROJETOS/_TESTES/ps1-testes}")
R=$W/ref/ps1-tests/gpu
I=$W/gerado/psn00b_inc                            # só os cabeçalhos de tipos da PSn00bSDK (não os de libc dela)
mkdir -p "$I" "$W/gpu" "$W/bin"
for h in psxgpu.h psxgte.h psxapi.h psxetc.h hwregs_c.h; do ln -sf "$W/ref/psn00bsdk/libpsn00b/include/$h" "$I/$h"; done
TESTES=("$@")
[ ${#TESTES[@]} -gt 0 ] || for d in "$R"/*/; do [ -f "$d/vram.png" ] && TESTES+=("$(basename "$d")"); done
[ ${#TESTES[@]} -gt 0 ] || { echo "roda_gpu.sh: nenhum teste com vram.png em $R (rode o roda_testes_ps1.sh primeiro)"; exit 2; }
for t in "${TESTES[@]}"; do
  # só nome simples de um teste que existe na referência (o nome vai para um rm -rf)
  [[ "$t" =~ ^[A-Za-z0-9_-]+$ && -f "$R/$t/vram.png" ]] || { echo "roda_gpu.sh: teste inválido ou sem vram.png: $t"; exit 2; }
  C=$W/gpu/$t; rm -rf "$C"; cp -r "$R/$t" "$C"
  f=$(ls "$C"/main.c* | head -1)
  # main() vira teste_main(); escrita direta no registrador GP0 vira chamada do shim
  case "$f" in
    *.cpp) CC=(g++ -std=gnu++17 -x c++); M='extern "C" int teste_main(void)' ;;
    *) CC=(gcc -std=gnu11); M='int teste_main(void)' ;;
  esac
  sed -i -E "s/\\bint main\\s*\\((void)?\\)/$M/; s/^\\s*volatile uint32_t\\s*\\*\\s*GP0\\s*=.*\$//; s/\\*GP0 = ([^;]*);/kit_gp0_escreve(\\1);/g" "$f"
  if ! "${CC[@]}" -O1 -w -I"$G" -I"$K" -I"$I" -I"$C" -c "$f" -o "$C/teste.o" 2> "$C/erro.txt" ||
     ! gcc -std=gnu11 -O1 -w -I"$G" -I"$K" -I"$I" -c "$G/shim.c" -o "$C/shim.o" 2>> "$C/erro.txt" ||
     ! gcc -std=gnu11 -O1 -w -I"$K" -c "$K/gpu.c" -o "$C/gpu.o" 2>> "$C/erro.txt" ||
     ! g++ "$C/teste.o" "$C/shim.o" "$C/gpu.o" -lm -o "$C/teste" 2>> "$C/erro.txt"; then
    echo "$t: não compilou ($(head -c 300 "$C/erro.txt" | tr '\n' ' '))"; continue
  fi
  # duas rodadas com a VRAM começando diferente: o ponto que muda não foi pintado pelo teste e fica fora da conta
  timeout 20 "$C/teste" "$C/kit.vram" "${QUADROS:-3}" 0x0000 > "$C/log.txt" 2>&1 || echo "$t: parou ($?)"
  timeout 20 "$C/teste" "$C/kit_b.vram" "${QUADROS:-3}" 0x7fff >> "$C/log.txt" 2>&1 || true
done
python3 "$G/compara_gpu.py" "$W" "${TESTES[@]}"
