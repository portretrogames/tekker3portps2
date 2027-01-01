#!/bin/bash
# leitura_vram.sh — a leitura da VRAM pelo jogo (GP0 C0h) depois de desenhar no GS (kit 0.69.0). Sai 0 se passou.
#   leitura_vram.sh [--kit PASTA] [--console]      --console: PS2 real, pelo rgforge (fila da bancada)
set -uo pipefail
AQUI=$(cd "$(dirname "$(readlink -f "$0")")" && pwd)
KIT=$(cd "$AQUI/../../.." && pwd); onde=pcsx2
while [ $# -gt 0 ]; do case "$1" in
    --kit) KIT=$(cd "${2:?--kit PASTA}" && pwd) || exit 2; shift 2 ;;
    --console) onde=console; shift ;;
    *) sed -n '2,3p' "$0"; exit 2 ;;
esac; done
PCSX2=${RG_PCSX2:-$HOME/emuladores-mcp/pcsx2/build/bin/pcsx2-qt}
export PS2DEV=${PS2DEV:-$HOME/ps2dev/ps2dev}; export PS2SDK=${PS2SDK:-$PS2DEV/ps2sdk}
export PATH="$PATH:$PS2DEV/bin:$PS2DEV/ee/bin"
T=$(mktemp -d "${TMPDIR:-$HOME/.cache}/leitura_vram.XXXXXX") || exit 2
XP=""; EP=""
trap '[ -n "$EP" ] && kill $EP; [ -n "$XP" ] && kill $XP; rm -rf "$T"' EXIT
mips64r5900el-ps2-elf-gcc -D_EE -O2 -G0 -Wall -I"$KIT/ps1" -I"$KIT/comum" -I"$PS2SDK/ee/include" -I"$PS2SDK/common/include" \
    -I"$PS2DEV/gsKit/include" "$AQUI/leitura_vram.c" "$KIT/ps1/gpu.c" "$KIT/ps1/gs_render.c" "$KIT/comum/tela_gs.c" \
    -T"$PS2SDK/ee/startup/linkfile" -L"$PS2SDK/ee/lib" -L"$PS2DEV/gsKit/lib" -Wl,-zmax-page-size=128 \
    -lgskit -ldmakit -o "$T/leitura.elf" || exit 2
if [ $onde = console ]; then
    ( cd "$T" && rgforge console leitura.elf --pasta --seg "${SEG:-25}" --saida "$T/foto.jpg" ) > "$T/rgforge.txt" 2>&1
    cp "$T/foto.log" "$T/log" 2>/dev/null || cat "$T/rgforge.txt"
else
    : > "$T/tela"
    Xvfb -displayfd 3 -screen 0 1280x720x24 -nolisten tcp 3>"$T/tela" >/dev/null 2>&1 & XP=$!
    for _ in $(seq 20); do [ -s "$T/tela" ] && break; sleep 0.25; done
    env -u WAYLAND_DISPLAY QT_QPA_PLATFORM=xcb DISPLAY=":$(cat "$T/tela")" "$PCSX2" -nogui -batch -fastboot -logfile "$T/log" \
        -elf "$T/leitura.elf" > "$T/pcsx2.txt" 2>&1 & EP=$!
    for _ in $(seq "${SEG:-50}"); do grep -aqs "LEITURA: FIM" "$T/log" && break; kill -0 $EP 2>/dev/null || break; sleep 1; done
fi
grep -a "LEITURA:" "$T/log" | sed 's/.*LEITURA: //'
grep -aq "LEITURA: .*: PASSA" "$T/log"
