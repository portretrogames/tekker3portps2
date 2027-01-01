#!/usr/bin/env bash
# Verificação rápida do port do Tekken 3 (rodar dentro de Codigo/):
#   ./check.sh    testes no PC (make test) + build do EE (make -j3) + git status
# Não roda o PCSX2 nem o console: vídeo, som, cartão e tempo se confirmam
# no PCSX2 (rgforge pc ps2/tekken3.elf) e na bancada (rgforge console; o PCSX2 perdoa erros que
# o console não perdoa).
# Este port não tem variáveis de diagnóstico no Makefile (flags fixas: regra 7
# do CLAUDE.md); mesmo assim o build roda com `env -u` nas mais comuns, para uma
# variável esquecida no terminal não mudar o resultado.
set -euo pipefail

[ -f ps2/Makefile ] || { echo "ERRO: rode dentro de Codigo/"; exit 1; }

# ambiente do ps2dev (o mesmo do CLAUDE.md), se o terminal ainda não tiver
export PS2DEV="${PS2DEV:-$HOME/ps2dev/ps2dev}"
export PS2SDK="${PS2SDK:-$PS2DEV/ps2sdk}"
export PATH="$PATH:$PS2DEV/bin:$PS2DEV/ee/bin"

LOG_TESTE=$(mktemp /tmp/tekken3_check_teste.XXXXXX)
LOG_BUILD=$(mktemp /tmp/tekken3_check_build.XXXXXX)

echo "=== 1. Testes no PC (make test) ==="
if ! (cd ps2 && make test) > "$LOG_TESTE" 2>&1; then
    tail -30 "$LOG_TESTE"
    echo "❌ make test falhou (log completo em $LOG_TESTE)"
    exit 1
fi
echo "✅ make test ok"
rm -f "$LOG_TESTE"

echo "=== 2. Build do EE (make -j3) ==="
# make para sozinho se o multiplicador 1 (HI1/LO1) aparecer fora de gte.o
if ! (cd ps2 && env -u CFLAGS -u EE_CFLAGS -u LOG make -j3) > "$LOG_BUILD" 2>&1; then
    awk '/ error|erro:|Error [0-9]|FAILED/ { print; if (++n == 20) exit }' "$LOG_BUILD"
    tail -20 "$LOG_BUILD"
    echo "❌ build falhou (log completo em $LOG_BUILD)"
    exit 1
fi
# o make para se faltar o build/mult1_ok, mas confere de novo (guarda da regra 7)
[ -f ps2/build/mult1_ok ] || { echo "❌ build/mult1_ok ausente (conferência do multiplicador 1)"; exit 1; }
[ -f ps2/tekken3.elf ] || { echo "❌ ps2/tekken3.elf não foi gerado"; exit 1; }
AVISOS=$(awk '/warning:/ { n++ } END { print n + 0 }' "$LOG_BUILD")
echo "✅ build ok: ps2/tekken3.elf ($(wc -c < ps2/tekken3.elf) bytes), avisos do gcc neste make: $AVISOS"
# awk em vez de grep | head: com pipefail, o head fechando o pipe derrubaria o script
if [ "$AVISOS" -gt 0 ]; then
    awk '/warning:/ { print; if (++n == 15) exit }' "$LOG_BUILD"
fi
rm -f "$LOG_BUILD"

# Memória do EE: medido 21,2 MB carregados (text 7,3 + data 0,15 + bss 13,8) dos
# 32 MB. Só avisa se passar de 26 MB (folga para pilha, audsrv e buffers do GS).
if command -v mips64r5900el-ps2-elf-size > /dev/null 2>&1; then
    TOTAL=$(mips64r5900el-ps2-elf-size ps2/tekken3.elf | awk 'NR == 2 { print $1 + $2 + $3 }')
    echo "ℹ️  tekken3.elf carregado: $TOTAL bytes (limite de aviso: 27262976 = 26 MB)"
    if [ "${TOTAL:-0}" -gt 27262976 ]; then
        echo "⚠️  o ELF carregado passou de 26 MB dos 32 MB do EE: confira text/bss"
    fi
fi

echo "=== 2b. Kit (cópia do ps2-port-kit) ==="
# kit/ é cópia da base PORT RETROGAMES/PS2/ps2-port-kit (kit/ORIGEM.txt): corrigir
# lá e sincronizar, nunca aqui. Sem a base (clone do GitHub), só mostra a origem.
BASE_KIT="../../../ps2-port-kit"
if [ -x "$BASE_KIT/ferramentas/sincronizar.sh" ]; then
    "$BASE_KIT/ferramentas/sincronizar.sh" --conferir --sem-snes kit || { echo "❌ kit/ diferente da base"; exit 1; }
else
    echo "ℹ️  base ps2-port-kit não encontrada; kit/: $(head -1 kit/ORIGEM.txt 2>/dev/null)"
fi

echo "=== 3. Git ==="
# -uall: arquivo dentro de pasta nova aparece com o caminho (senão só "?? pasta/");
# cut tira o prefixo de status ("?? "); quotepath=false: acentos sem aspas
STATUS=$(git -c core.quotepath=false status --porcelain -uall) ||
    { echo "❌ git status falhou"; exit 1; }
PROIBIDOS=$(printf '%s\n' "$STATUS" | cut -c4- |
    grep -Ei '\.(elf|bin|cue|iso|ppf|o)$|(^|/)(ROM|gerado|referencia|build[^/]*|disc|entrega)/|SLUS_|(^|/)[^/]*log[^/]*\.txt$|spu_trace' || true)
if [ -n "$PROIBIDOS" ]; then
    echo "🚨 arquivo do jogo, binário ou log no git status:"
    echo "$PROIBIDOS"
    exit 1
fi
echo "✅ nada do jogo (gerado/, referencia/, *.elf, *.bin, logs) no git status"
