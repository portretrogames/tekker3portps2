#!/usr/bin/env bash
# =============================================================================
# novo_port_ps1.sh — começa o port NATIVO de qualquer jogo de PS1 para o PS2
# (kit 0.35.0). É o portar_crash.sh dos Crash, generalizado: mesmo caminho do
# Tekken 3 e dos Crash (psxrecomp: EXE do PS1 -> C; camada ps1/ do kit; telas
# do kit). Do disco ao ELF num comando; depois é o ROTEIRO.md.
#
# USO
#   novo_port_ps1.sh --id spyro --nome "Spyro the Dragon" --imagem "/x/Spyro (USA).cue"
#        [--tela "SPYRO"] [--destino "<PS2>/Playstation 1/Spyro the Dragon"]
#        [--sem-v56] [--etapa X | --so X]
#   novo_port_ps1.sh --destino "<pasta do port>" --etapa gerar
#        (de novo: a ficha fica em <destino>/novo_port.env)
#
#   --id      nome curto, minúsculas e números (vira pasta Codigo/<id>, <id>.elf,
#             APPS/<ID>); até 8 letras
#   --nome    nome do jogo (telas, criador, title.cfg)
#   --tela    título em maiúsculas nas telas do kit (padrão: --nome em maiúsculas)
#   --imagem  .cue ou .bin (2352 bytes/setor) do SEU disco; .iso não serve
#   --sem-v56 o jogo troca de pilha à mão ($sp usado como dado): sem o atalho V56
#
# ETAPAS (na ordem; --etapa X começa em X, --so X faz só X)
#   checar    ferramentas, repositório Codigo/, cópia do kit, emissores do psxrecomp
#   preparar  lê o disco (SYSTEM.CNF -> EXE), extrai o EXE, projeto do psxrecomp
#   gerar     recompila o EXE para C -> Codigo/gerado/<id>
#   ps2       Codigo/<id> a partir de kit/modelos/port_ps1_recomp (só na 1ª vez;
#             --refazer-modelo apaga e copia de novo) e preenche os nomes
#   compilar  make -> <id>.elf ; tools/gerar_elf.sh -> "ELF OU ISO TESTE/APPS/<ID>"
#   testar    rgforge pc (PCSX2 sem tela, com veredito), se existir
# Logs: <destino>/logs/<id>_<etapa>.log
# =============================================================================
set -euo pipefail

KIT="$(cd "$(dirname "$(readlink -f "$0")")/../.." && pwd)"
PS2DIR="$(dirname "$KIT")"
MODELO="$KIT/modelos/port_ps1_recomp"
T3="$PS2DIR/Playstation 1/Tekken 3/Codigo"                # psxrecomp e o EXE de referência
PSXR="$T3/referencia/Tekken3Recompiled/psxrecomp"
NOVO_PROJ="$PSXR/tools/new_project_layout"

export PS2DEV="${PS2DEV:-$HOME/ps2dev/ps2dev}"
export PS2SDK="${PS2SDK:-$PS2DEV/ps2sdk}"
export PATH="$PATH:$PS2DEV/bin:$PS2DEV/ee/bin"
JOBS="$(nproc)"
ETAPAS=(checar preparar gerar ps2 compilar testar)

c_ok()  { printf '\033[32m%s\033[0m\n' "$*"; }
c_av()  { printf '\033[33m!! %s\033[0m\n' "$*" >&2; }
morre() { printf '\033[31mERRO: %s\033[0m\n' "$*" >&2; exit 1; }
titulo(){ printf '\n\033[1;36m==> %s\033[0m\n' "$*"; }
roda()  { local log="$1"; shift; if ! "$@" >"$log" 2>&1; then tail -n 40 "$log" >&2; morre "falhou (log: $log)"; fi; }

# ---------- argumentos -----------------------------------------------------
ID=""; NOME=""; TELA=""; IMAGEM=""; DESTINO=""; SEM_V56=""; INICIO="checar"; SO=""; REFAZER=""
while [ $# -gt 0 ]; do
  case "$1" in
    --id) ID="$2"; shift 2 ;;
    --nome) NOME="$2"; shift 2 ;;
    --tela) TELA="$2"; shift 2 ;;
    --imagem) IMAGEM="$2"; shift 2 ;;
    --destino) DESTINO="$2"; shift 2 ;;
    --sem-v56) SEM_V56=1; shift ;;
    --refazer-modelo) REFAZER=1; shift ;;
    --etapa) INICIO="$2"; shift 2 ;;
    --so) SO="$2"; shift 2 ;;
    -h|--help) sed -n '2,33p' "$0"; exit 0 ;;
    *) morre "argumento desconhecido: $1 (veja --help)" ;;
  esac
done
[ -n "$DESTINO" ] || { [ -n "$NOME" ] && DESTINO="$PS2DIR/Playstation 1/$NOME"; } || true
[ -n "$DESTINO" ] || morre "falta --nome (ou --destino de um port já começado); veja --help"
mkdir -p "$DESTINO"; DESTINO="$(cd "$DESTINO" && pwd)"
FICHA="$DESTINO/novo_port.env"
if [ -f "$FICHA" ]; then
  # o que veio na linha de comando vale mais que a ficha
  _ID="$ID"; _NOME="$NOME"; _TELA="$TELA"; _IMG="$IMAGEM"; _V56="$SEM_V56"
  # shellcheck disable=SC1090
  source "$FICHA"
  ID="${_ID:-$ID}"; NOME="${_NOME:-$NOME}"; TELA="${_TELA:-$TELA}"; IMAGEM="${_IMG:-$IMAGEM}"; SEM_V56="${_V56:-$SEM_V56}"
fi
{ [ -n "$ID" ] && [ -n "$NOME" ] && [ -n "$IMAGEM" ]; } || morre "faltam --id, --nome ou --imagem (veja --help)"
[[ "$ID" =~ ^[a-z][a-z0-9]{0,7}$ ]] || morre "--id: até 8 letras/números minúsculos, começando por letra (ex.: spyro1)"
[ -n "$TELA" ] || TELA="$(printf '%s' "$NOME" | tr '[:lower:]' '[:upper:]')"
LO="$ID"; UP="$(printf '%s' "$ID" | tr '[:lower:]' '[:upper:]')"; CAM="${UP:0:1}${LO:1}"
printf 'ID=%q\nNOME=%q\nTELA=%q\nIMAGEM=%q\nSEM_V56=%q\n' "$ID" "$NOME" "$TELA" "$IMAGEM" "$SEM_V56" > "$FICHA"

COD="$DESTINO/Codigo"; LOGS="$DESTINO/logs"; REF="$COD/referencia/$LO"; D="$COD/$LO"
mkdir -p "$LOGS"

deve_rodar() {
  local e="$1"
  if [ -n "$SO" ]; then [ "$e" = "$SO" ]; return; fi
  local i ini=-1 cur=-1
  for i in "${!ETAPAS[@]}"; do
    [ "${ETAPAS[$i]}" = "$INICIO" ] && ini=$i
    [ "${ETAPAS[$i]}" = "$e" ] && cur=$i
  done
  [ $ini -ge 0 ] || morre "etapa desconhecida: $INICIO"
  [ $cur -ge $ini ]
}

# =============================================================================
etapa_checar() {
  titulo "Conferindo ferramentas e pastas"
  local f falta=0
  for f in python3 git gcc cmake ninja node make rsync mips64r5900el-ps2-elf-gcc; do
    command -v "$f" >/dev/null || { c_av "falta: $f"; falta=1; }
  done
  [ -d "$MODELO" ] || { c_av "modelo não achado: $MODELO"; falta=1; }
  [ -f "$PSXR/psxrecomp_cli.py" ] || { c_av "psxrecomp não achado: $PSXR"; falta=1; }
  [ -f "$T3/referencia/exe/SLUS_004.02" ] || { c_av "EXE de referência do Tekken 3 não achado (rotinas da Psy-Q por bytes)"; falta=1; }
  [ -d "$PS2DEV/gsKit" ] || { c_av "gsKit não achado em $PS2DEV/gsKit"; falta=1; }
  [ $falta = 0 ] || morre "corrija o que falta acima (ambiente: export PS2DEV=~/ps2dev/ps2dev)"

  mkdir -p "$COD/referencia" "$COD/gerado"
  if [ ! -d "$COD/.git" ]; then
    git -C "$COD" init -q
    cat > "$COD/.gitignore" <<'GI'
# NUNCA publicar: dump do jogo e código derivado do jogo original
gerado/
referencia/
disc/
*.bin
*.BIN
*.cue
*.iso
SLUS_*
SCUS_*
SCES_*
SCPS_*
SLES_*
SLPS_*
SLPM_*
build/
*.o
*.elf
*.log
__pycache__/
revisoes/
GI
    c_ok "repositório novo em Codigo/ (uso interno, sem GitHub)"
    case "$DESTINO" in "$PS2DIR"/*) bash "$KIT/ferramentas/instalar_aviso.sh" "$COD" >/dev/null && c_ok "aviso do MURAL instalado" ;; esac
  fi
  roda "$LOGS/kit_sincronizar.log" bash "$KIT/ferramentas/sincronizar.sh" --sem-snes "$COD/kit"
  c_ok "kit copiado para Codigo/kit ($(head -n1 "$COD/kit/ORIGEM.txt" 2>/dev/null))"
  ln -sfn "$PSXR" "$COD/referencia/psxrecomp"
  if [ ! -f "$COD/referencia/.emissores_ok" ]; then
    titulo "Conferindo os emissores do psxrecomp"
    tr -d '\r' < "$PSXR/tools/ci/build_emitters.sh" > /tmp/novo_port_build_emitters.sh
    ( cd "$PSXR/.." && roda "$LOGS/emissores.log" bash /tmp/novo_port_build_emitters.sh --jobs "$JOBS" )
    touch "$COD/referencia/.emissores_ok"
  fi
  c_ok "tudo certo"
}

# =============================================================================
etapa_preparar() {
  titulo "$NOME — lendo o disco"
  mkdir -p "$REF/disc" "$REF/seeds"
  # identidade.env: EXE, volume, faixas (dados + áudio), tamanhos e CRCs para o criador
  python3 "$KIT/ferramentas/novo_port_ps1/ler_disco.py" "$IMAGEM" "$REF"
  # shellcheck disable=SC1091
  source "$REF/identidade.env"
  ln -sfn "$DADOS" "$REF/disc/$UP.BIN"
  [ -z "$CDDA" ] || ln -sfn "$CDDA" "$REF/disc/${UP}_2.BIN"
  # só para consulta (tipo real de cada arquivo, canais de XA, posições presas no programa): falhar aqui não para o port
  if python3 "$KIT/ferramentas/novo_port_ps1/disco_ps1.py" mapa "$DADOS" --curto > "$LOGS/${LO}_disco.txt" 2>&1; then
    echo "   mapa do disco: $LOGS/${LO}_disco.txt"
  else c_av "mapa do disco não saiu (ver $LOGS/${LO}_disco.txt); o port segue"; fi
  printf 'FILE "%s.BIN" BINARY\n  TRACK 01 MODE2/2352\n    INDEX 01 00:00:00\n' "$UP" > "$REF/disc/$UP.cue"
  ln -sfn "$PSXR" "$REF/psxrecomp"
  ( cd "$REF" && roda "$LOGS/${LO}_probe.log" python3 "$NOVO_PROJ/probe_disc.py" "disc/$UP.cue" \
      --write-game-toml game.toml --write-seeds seeds/ghidra_funcs.txt \
      --write-catalog catalog_identity.json --display-name "$NOME" --players 1 )
  # o emissor resolve caminho relativo fora da pasta do projeto: exe, disc, seeds e out_dir absolutos
  python3 - "$REF/game.toml" "$REF" <<'PY'
import re, sys
p, ref = sys.argv[1], sys.argv[2]
s = open(p, encoding="utf-8").read()
for k in ("exe", "disc", "seeds", "out_dir"):
    s = re.sub(rf'^({k}\s*=\s*")(?!/)([^"]+)"', lambda m: f'{m.group(1)}{ref}/{m.group(2)}"', s, flags=re.M)
open(p, "w", encoding="utf-8").write(s)
PY
  [ -f "$REF/symbols.toml" ] || cp "$T3/referencia/Tekken3Recompiled/symbols.toml" "$REF/symbols.toml"
  # sementes extras (funções chamadas por ponteiro: log "função não achada" ou Ghidra)
  if [ -s "$DESTINO/sementes.txt" ]; then
    { echo "# Funcoes chamadas por ponteiro (port PS2)"; cat "$DESTINO/sementes.txt"; } >> "$REF/seeds/ghidra_funcs.txt"
    echo "   + $(grep -c . "$DESTINO/sementes.txt") sementes de sementes.txt"
  fi
  c_ok "$NOME pronto para recompilar ($EXE, $(grep -vc '^#' "$REF/seeds/ghidra_funcs.txt") sementes)"
}

# =============================================================================
etapa_gerar() {
  # shellcheck disable=SC1091
  source "$REF/identidade.env"
  local dst="$COD/gerado/$LO"
  titulo "$NOME — recompilando $EXE para C (alguns minutos)"
  gera() { ( cd "$REF" && python3 psxrecomp/psxrecomp_cli.py generate --config game.toml \
             --project-root . --disc "disc/$UP.cue" --no-toolchain-download ); }
  if ! gera >"$LOGS/${LO}_gerar.log" 2>&1; then
    if grep -q '^strict *= *true' "$REF/game.toml"; then
      c_av "strict falhou; de novo com strict = false (o que faltar vai para o interpretador do kit)"
      cp "$LOGS/${LO}_gerar.log" "$LOGS/${LO}_gerar_strict.log"
      sed -i 's/^strict *= *true/strict = false/' "$REF/game.toml"
      gera >"$LOGS/${LO}_gerar.log" 2>&1 || { tail -n 40 "$LOGS/${LO}_gerar.log" >&2; morre "geração falhou"; }
    else
      tail -n 40 "$LOGS/${LO}_gerar.log" >&2; morre "geração falhou"
    fi
  fi
  rm -rf "$dst"; mkdir -p "$dst"
  cp "$REF"/generated/"${EXE}"_* "$dst/"
  local nsh; nsh=$(ls "$dst"/"${EXE}"_full_*.c 2>/dev/null | wc -l)
  [ "$nsh" -gt 0 ] || morre "nenhum ${EXE}_full_*.c gerado"
  c_ok "$nsh arquivos de código + despacho em Codigo/gerado/$LO"
  # só para consulta: rotinas que ficaram para o interpretador e dados que viraram código
  if python3 "$KIT/ps1/ferramentas/confere_gerado.py" "$REF/disc/$EXE" "$dst" > "$LOGS/${LO}_confere_gerado.txt" 2>&1; then
    echo "   o que o gerador deixou de fora (candidatos, ler antes de usar): $LOGS/${LO}_confere_gerado.txt"
  else c_av "conferência do gerado não saiu (ver $LOGS/${LO}_confere_gerado.txt); o port segue"; fi
}

# =============================================================================
etapa_ps2() {
  titulo "$NOME — Codigo/$LO a partir do modelo do kit"
  if [ -n "$REFAZER" ]; then rm -rf "$D"; fi
  if [ -d "$D/runtime" ]; then
    c_av "Codigo/$LO já existe: o modelo não é copiado de novo (--refazer-modelo apaga e copia)"
    return
  fi
  mkdir -p "$D"; rsync -a "$MODELO/" "$D/"
  ln -sfn "$REF/disc/$UP.BIN" "$D/$UP.BIN"
  local op=(); [ -z "$SEM_V56" ] || op+=(--sem-v56)
  python3 "$KIT/ferramentas/novo_port_ps1/preencher_modelo.py" "$D" "$REF/identidade.env" \
      "$T3/referencia/exe/SLUS_004.02" --id "$ID" --nome "$NOME" --tela "$TELA" "${op[@]}" \
    || morre "preencher o modelo falhou"
  c_av "telas: as do Yu-Gi-Oh (runtime/ajustes.c, tema_disco.c). Troque a arte pela deste jogo: ROTEIRO.md, \"Telas e tema do jogo\""
  if ! git -C "$COD" rev-parse -q --verify HEAD >/dev/null; then
    git -C "$COD" add -A . && git -C "$COD" commit -q -m "port novo de $NOME (novo_port_ps1.sh, modelo do kit)" && c_ok "1º commit em Codigo/"
  fi
  c_ok "Codigo/$LO montado (jogo.h, Makefile, tools, criador, pacote)"
  c_av "ícone do save (runtime/cartao_icone.h) ainda é o do modelo: tools/gerar_icone.py"
}

# =============================================================================
etapa_compilar() {
  titulo "$NOME — compilando (make -j$JOBS)"
  roda "$LOGS/${LO}_make.log" make -C "$D" -j"$JOBS"
  echo "   avisos do gcc: $(grep -c 'warning:' "$LOGS/${LO}_make.log" || true)"
  "$PS2DEV/ee/bin/mips64r5900el-ps2-elf-size" "$D/$LO.elf" | tail -n1 | \
    awk '{printf "   ELF carregado: %.1f MB de 32 MB (text %.1f, data %.2f, bss %.1f)\n", $4/1048576, $1/1048576, $2/1048576, $3/1048576}'
  titulo "$NOME — pacote (APPS/$UP)"
  ( cd "$D" && roda "$LOGS/${LO}_pacote.log" bash tools/gerar_elf.sh )
  local dest="$DESTINO/ELF OU ISO TESTE/APPS/$UP"
  # shellcheck disable=SC1091
  source "$REF/identidade.env"
  ln -sfn "$DADOS" "$dest/$UP.BIN"
  [ -z "$CDDA" ] || ln -sfn "$CDDA" "$dest/${UP}_2.BIN"
  c_ok "$dest/$LO.elf (+ $UP.BIN)"
}

etapa_testar() {
  if ! command -v rgforge >/dev/null; then c_av "rgforge não está no PATH: teste no PCSX2/console à mão"; return; fi
  titulo "$NOME — PCSX2 sem tela (rgforge pc, 75 s: antes disso a tela é a abertura do kit)"
  ( cd "$D" && rgforge pc "$LO.elf" --seg 75 ) 2>&1 | tee "$LOGS/${LO}_teste.log" | tail -n 5
}

# =============================================================================
for e in "${ETAPAS[@]}"; do if deve_rodar "$e"; then "etapa_$e"; fi; done
f="$DESTINO/ELF OU ISO TESTE/APPS/$UP/$LO.elf"
titulo "Resumo"
if [ -f "$f" ]; then c_ok "$(du -h "$f" | cut -f1)  $f"; else c_av "sem ELF ainda (ver $LOGS)"; fi
cat <<FIM

Próximos passos: $KIT/ferramentas/novo_port_ps1/ROTEIRO.md
  * "função não achada" no log -> endereço em $DESTINO/sementes.txt e --etapa preparar
  * console: rgforge console Codigo/$LO/$LO.elf --pasta --seg 75
FIM
