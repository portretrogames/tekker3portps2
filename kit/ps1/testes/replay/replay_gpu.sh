#!/bin/bash
# replay_gpu.sh — redesenha quadros gravados de um jogo com o gs_render.c do kit e compara com a referência.
#
#   replay_gpu.sh confere    [opções] [nome...]   PASSA, DIFERENTE ou ERRO por gravação
#   replay_gpu.sh referencia [opções] [nome...]   guarda o desenho de agora como o certo
#   replay_gpu.sh software   [opções] [nome...]   só informa: o GS contra o desenho em software do gpu.c
#   replay_gpu.sh ps1        [opções]             os testes gpu/ do ps1-tests no GS, contra a foto da VRAM de um PS1
#                                               de verdade (rode antes o gpu_pc/roda_gpu.sh, que os compila)
# Opções: --kit PASTA  usa o ps1/ e o comum/ de outra cópia do kit (padrão: esta)
#         --console    no PS2 real (rgforge console, com a trava da bancada); sem ela, PCSX2 em software, sem janela
#         --limite N   pontos diferentes por quadro que ainda passam (padrão 0)
# Gravações, referências e saídas: $PS1_REPLAY (padrão ~/PROJETOS/_TESTES/ps1-replay). Têm dados dos jogos: nunca no git.
set -uo pipefail
AQUI=$(cd "$(dirname "$(readlink -f "$0")")" && pwd)
KIT=$(cd "$AQUI/../../.." && pwd)
W=${PS1_REPLAY:-$HOME/PROJETOS/_TESTES/ps1-replay}
PCSX2=${RG_PCSX2:-$HOME/emuladores-mcp/pcsx2/build/bin/pcsx2-qt}
export PS2DEV=${PS2DEV:-$HOME/ps2dev/ps2dev}; export PS2SDK=${PS2SDK:-$PS2DEV/ps2sdk}
export PATH="$PATH:$PS2DEV/bin:$PS2DEV/ee/bin"
modo=${1:-}; shift || true
case "$modo" in confere|referencia|software|ps1) ;; *) sed -n '2,14p' "$0"; exit 2 ;; esac
onde=pcsx2; limite=0; nomes=()
while [ $# -gt 0 ]; do case "$1" in
    --kit) KIT=$(cd "${2:?--kit PASTA}" && pwd) || exit 2; shift 2 ;;
    --console) onde=console; shift ;;
    --limite) limite=${2:?--limite N}; shift 2 ;;
    -*) echo "opção desconhecida: $1"; exit 2 ;;
    *) nomes+=("$1"); shift ;;
esac; done
if [ "$modo" = ps1 ]; then nomes=(ps1)
elif [ ${#nomes[@]} = 0 ]; then for g in "$W"/*.rgp; do [ -e "$g" ] && nomes+=("$(basename "$g" .rgp)"); done; fi
[ ${#nomes[@]} -gt 0 ] || { echo "nenhuma gravação .rgp em $W"; exit 2; }

T=$(mktemp -d "${TMPDIR:-$HOME/.cache}/replay_gpu.XXXXXX") || exit 2
XP=""; EP=""
parar() { [ -n "$1" ] || return 0; kill "$1" 2>/dev/null; for _ in 1 2 3 4 5 6; do kill -0 "$1" 2>/dev/null || return 0; sleep 0.5; done; kill -9 "$1" 2>/dev/null; }
trap 'parar "$EP"; parar "$XP"; rm -rf "$T"' EXIT
trap 'exit 130' INT TERM

INCS=(-I"$KIT/ps1" -I"$KIT/comum" -I"$AQUI")
if [ "$modo" = software ]; then
    gcc -std=gnu11 -O2 -w "${INCS[@]}" "$KIT/ps1/gpu.c" "$AQUI/repete_gpu.c" -o "$T/repete_pc" || exit 2
fi
RAPIDO=(); [ "$modo" = ps1 ] && RAPIDO=(-DPILHAS=1u -DPASSADAS=1)   # aí o tempo não interessa
mips64r5900el-ps2-elf-gcc "${RAPIDO[@]}" -D_EE -O2 -G0 -w "${INCS[@]}" -I"$PS2SDK/ee/include" -I"$PS2SDK/common/include" \
    -I"$PS2DEV/gsKit/include" "$AQUI/repete_gpu.c" "$KIT/ps1/gpu.c" "$KIT/ps1/gs_render.c" "$KIT/comum/tela_gs.c" \
    -T"$PS2SDK/ee/startup/linkfile" -L"$PS2SDK/ee/lib" -L"$PS2DEV/gsKit/lib" -Wl,-zmax-page-size=128 \
    -lgskit -ldmakit -o "$T/repete.elf" || { echo "REPLAY: ERRO | o ELF não compilou"; exit 2; }

roda() {    # nome -> $T/SAIDA.BIN e $T/log
    rm -f "$T/SAIDA.BIN" "$T/log" "$T/GRAVACAO.RGP"; ln -s "$1" "$T/GRAVACAO.RGP"
    if [ $onde = console ]; then
        ( cd "$T" && ESPERA=${ESPERA:-14000} rgforge console repete.elf --pasta --seg "${SEG:-60}" --saida "$T/foto.jpg" ) > "$T/rgforge.txt" 2>&1
        cp "$T/foto.log" "$T/log" 2>/dev/null
    else
        : > "$T/tela"
        Xvfb -displayfd 3 -screen 0 1280x720x24 -nolisten tcp 3>"$T/tela" >/dev/null 2>&1 & XP=$!
        for _ in $(seq 20); do [ -s "$T/tela" ] && break; sleep 0.25; done
        env -u WAYLAND_DISPLAY QT_QPA_PLATFORM=xcb DISPLAY=":$(cat "$T/tela")" "$PCSX2" -nogui -batch -fastboot -logfile "$T/log" \
            -elf "$T/repete.elf" > "$T/pcsx2.txt" 2>&1 & EP=$!
        for _ in $(seq "${SEG:-120}"); do grep -aqs "REPETE: FIM" "$T/log" && break; kill -0 $EP 2>/dev/null || break; sleep 1; done
        parar "$EP"; parar "$XP"; EP=""; XP=""
    fi
    grep -aq "REPETE: quadros=.*gravacao=ok" "$T/log"
}

if [ "$modo" = ps1 ]; then
    P=$(realpath -m "${PS1_TESTES:-$HOME/PROJETOS/_TESTES/ps1-testes}"); testes=()
    gcc -std=gnu11 -O1 -w "${INCS[@]}" -c "$AQUI/grava_pc.c" -o "$T/grava_pc.o" || exit 2
    for d in "$P"/gpu/*/; do
        t=$(basename "$d"); [ -f "$d/teste.o" ] || continue
        g++ "$d"/{teste,shim,gpu}.o "$T/grava_pc.o" -Wl,--wrap=ps2_gpu_gp0,--wrap=ps2_gpu_gp1,--wrap=ps2_gpu_read -lm -o "$T/t" || continue
        for cor in 0 0xFFFFFF; do RGP_ARQ="$T/ps1.rgp" RGP_COR=$cor timeout 20 "$T/t" /dev/null 3 > /dev/null 2>&1; done
        testes+=("$t"); mkdir -p "$T/w/gpu/$t"
    done
    [ ${#testes[@]} -gt 0 ] || { echo "sem testes compilados em $P/gpu: rode o gpu_pc/roda_gpu.sh"; exit 2; }
    ln -s "$P/ref" "$T/w/ref"
    roda "$T/ps1.rgp" || { mkdir -p "$W/saida"; cp "$T/log" "$W/saida/ps1.log" 2>/dev/null; ls -l "$T/SAIDA.BIN" 2>/dev/null | awk '{print "           SAIDA.BIN com " $5 " bytes: se está incompleta, aumente SEG"}'; echo "ERRO       ps1: não rodou (log: $W/saida/ps1.log)"; exit 1; }
    python3 - "$T" "${testes[@]}" <<'FIM' || exit 1
import sys
T, testes, n = sys.argv[1], sys.argv[2:], 32 + 1048576
d = open(T + "/SAIDA.BIN", "rb").read()
if len(d) != 2 * len(testes) * n: sys.exit(f"ERRO       ps1: {len(d) / n} quadros para {len(testes)} testes")
for i, t in enumerate(testes):
    for j, nome in enumerate(("kit", "kit_b")):
        k = (2 * i + j) * n
        open(f"{T}/w/gpu/{t}/{nome}.vram", "wb").write(d[k + 32:k + n])
FIM
    python3 "$AQUI/../gpu_pc/compara_gpu.py" "$T/w" "${testes[@]}"; ruim=$?
    for t in "${testes[@]}"; do mkdir -p "$W/saida/ps1"; cp "$T/w/gpu/$t/folha.png" "$W/saida/ps1/$t.png"; done
    echo "folhas (kit no GS | PS1 | diferença): $W/saida/ps1"
    exit $ruim
fi
ruim=0
mkdir -p "$W/saida"
for n in "${nomes[@]}"; do
    [ -f "$W/$n.rgp" ] || { echo "ERRO       $n: sem $W/$n.rgp"; ruim=1; continue; }
    if ! roda "$W/$n.rgp"; then
        cp "$T/log" "$W/saida/$n.log" 2>/dev/null
        echo "ERRO       $n: $(grep -a 'REPETE: ERRO' "$T/log" | head -1) (log: $W/saida/$n.log)"; ruim=1; continue
    fi
    grep -a "REPETE: tempo" "$T/log" | sed 's/.*cpu_us=\([0-9]*\) total_us=\([0-9]*\).*/\1 \2/' | awk -v n="$n" -v o="$onde" '{c+=$1;t+=$2;q++}
        END{if(q)printf "           %s: CPU %.2f ms, até o GS acabar %.2f ms por quadro (%s%s)\n",n,c/q/1000,t/q/1000,o,o=="pcsx2"?", não vale como medida":""}'
    ref="$W/$n.ref.$onde.xz"
    case "$modo" in
    referencia) xz -T0 -3 -c "$T/SAIDA.BIN" > "$ref" && echo "REFERENCIA $n ($(git -C "$KIT" describe --tags --always 2>/dev/null))" || ruim=1 ;;
    software) "$T/repete_pc" "$W/$n.rgp" "$T/soft.bin" > /dev/null || { ruim=1; continue; }
        python3 "$AQUI/compara_quadros.py" "$T/soft.bin" "$T/SAIDA.BIN" --nome "$n" --saida "$W/saida/$n-software" --informa ;;
    confere) [ -f "$ref" ] || { echo "ERRO       $n: sem referência ($onde); rode 'referencia' num kit bom"; ruim=1; continue; }
        xz -dc "$ref" > "$T/ref.bin"
        python3 "$AQUI/compara_quadros.py" "$T/ref.bin" "$T/SAIDA.BIN" --nome "$n" --saida "$W/saida/$n" --limite "$limite" || ruim=1 ;;
    esac
done
exit $ruim
