#!/bin/sh
# Rodada de medição QuantumMiner no Moto G54 (Dimensity 7020: cpu6,7=Cortex-A78, cpu0-5=Cortex-A55).
# Compara, com pausa de arrefecimento entre cada teste: threads x pinning x huge-pages (RandomX light)
# e threads x afinidade (MinotaurX via cpuminer-opt --benchmark, se o binário suportar).
#
# Ambiente controlado (fazer ANTES): carregador ligado, bateria >50%, temperatura inicial <=35 °C,
# tela desligada durante os testes, outros apps fechados, modo avião opcional (bench é offline),
# aparelho fora da capinha e sobre superfície fria. Wake-lock é pedido abaixo (Termux).
#
# Uso (Termux, na pasta com qminer/qminer-gui/cpuminer-opt):
#   bash rodada-quantum.sh                 # perfil curto (padrão)
#   PERFIL=completo bash rodada-quantum.sh # matriz maior (bem mais longa)
#   QMINER_DRY=1 bash rodada-quantum.sh    # só imprime os comandos, não mede
# Variáveis: QMINER_BIN (pasta dos binários, padrão .), SEG (s por teste, padrão 60),
#            PAUSA_SEG (padrão 120), LOG (arquivo de log).
# NÃO minera em pool e NÃO roda RandomX fast neste aparelho (regra do projeto).
set -u
BIN="${QMINER_BIN:-.}"; SEG="${SEG:-60}"; PAUSA_SEG="${PAUSA_SEG:-120}"; PERFIL="${PERFIL:-curto}"
[ "${QMINER_DRY:-0}" = 1 ] && PAUSA_SEG="${PAUSA_DRY:-0}"
LOG="${LOG:-rodada-quantum-$(date +%Y%m%d-%H%M%S).log}"
PIN="6,7,0,1,2,3"; MASCARA="0xcf"   # bits 0,1,2,3,6,7 (threads nos A78 + 4 A55)
# log + tela ao mesmo tempo, em sh POSIX (sem process substitution)
FIFO="$(mktemp -u 2>/dev/null || echo /tmp/rodada-quantum.fifo.$$)"
mkfifo "$FIFO" 2>/dev/null && { tee -a "$LOG" < "$FIFO" & exec > "$FIFO" 2>&1; rm -f "$FIFO"; }
agora(){ date '+%Y-%m-%d %H:%M:%S'; }
titulo(){ echo; echo "=== [$(agora)] $* ==="; }
pausa(){ [ "$PAUSA_SEG" -gt 0 ] && { echo "[$(agora)] pausa de arrefecimento: ${PAUSA_SEG}s (tela desligada)"; sleep "$PAUSA_SEG"; }; }
rodar(){ # rodar "rotulo" comando...
  rot="$1"; shift
  titulo "$rot"; echo "+ $*"
  if [ "${QMINER_DRY:-0}" = 1 ]; then echo "(dry-run: nao executado)"; return 0; fi
  timeout $((SEG + 120)) "$@"; echo "[$(agora)] fim: $rot (rc=$?)"
  pausa
}
temp_bat(){ command -v termux-battery-status >/dev/null 2>&1 && termux-battery-status 2>/dev/null | grep -E 'percentage|temperature|status' || echo "(sem termux-api: confira bateria/temperatura na mao)"; }

titulo "preflight"
echo "host: $(uname -a)"; echo "nproc: $(nproc 2>/dev/null || echo '?')  perfil: $PERFIL  SEG=$SEG PAUSA_SEG=$PAUSA_SEG log=$LOG"
grep -m1 -E 'Features|model name' /proc/cpuinfo 2>/dev/null || true
for c in 0 1 2 3 4 5 6 7; do printf 'cpu%s capacity=%s\n' "$c" "$(cat /sys/devices/system/cpu/cpu$c/cpu_capacity 2>/dev/null || echo '?')"; done
temp_bat
command -v termux-wake-lock >/dev/null 2>&1 && { termux-wake-lock; echo "wake-lock ligado (termux-wake-unlock ao terminar)"; }
[ -x "$BIN/qminer" ] || { echo "ERRO: $BIN/qminer nao encontrado/executavel (defina QMINER_BIN)"; exit 1; }

titulo "autoteste RandomX (vetores oficiais v1/v2, JIT e interpretado)"
rodar "qminer --selftest" "$BIN/qminer" --selftest
[ -x "$BIN/qminer-gui" ] && rodar "qminer-gui --selftest" "$BIN/qminer-gui" --selftest

# --- RandomX light: threads x pinning (ordem AB/BA p/ o calor nao favorecer um lado) ---
if [ "$PERFIL" = completo ]; then THREADS="1 2 4 6 8"; else THREADS="2 6"; fi
for t in $THREADS; do
  rodar "RX/0 light ${t}thr sem pin"        "$BIN/qminer" --bench --threads "$t" --seconds "$SEG" --hashes 10000000
  rodar "RX/0 light ${t}thr pin $PIN"       "$BIN/qminer" --bench --threads "$t" --seconds "$SEG" --hashes 10000000 --pin "$PIN"
  rodar "RX/0 light ${t}thr pin $PIN (rep)" "$BIN/qminer" --bench --threads "$t" --seconds "$SEG" --hashes 10000000 --pin "$PIN"
  rodar "RX/0 light ${t}thr sem pin (rep)"  "$BIN/qminer" --bench --threads "$t" --seconds "$SEG" --hashes 10000000
done
# huge-pages so na melhor config esperada (6 pinadas); no Android pode recuar sozinho (o log diz)
rodar "RX/0 light 6thr pin + huge-pages" "$BIN/qminer" --bench --threads 6 --seconds "$SEG" --hashes 10000000 --pin "$PIN" --huge-pages
rodar "RX/0 light 6thr pin (controle)"   "$BIN/qminer" --bench --threads 6 --seconds "$SEG" --hashes 10000000 --pin "$PIN"
temp_bat

# --- MinotaurX (cpuminer-opt): so benchmark offline; pool e teste manual separado ---
CPU_BIN=""; [ -x "$BIN/cpuminer-opt" ] && CPU_BIN="$BIN/cpuminer-opt"; [ -x "$BIN/cpuminer" ] && CPU_BIN="$BIN/cpuminer"
if [ -n "$CPU_BIN" ]; then
  titulo "cpuminer-opt: conferir flags suportadas"
  "$CPU_BIN" --help 2>&1 | grep -E 'cpu-affinity|benchmark|cpu-priority' || echo "(--help sem cpu-affinity/benchmark: conferir versao do motor)"
  if "$CPU_BIN" --help 2>&1 | grep -q -- '--benchmark'; then
    AFF=""; "$CPU_BIN" --help 2>&1 | grep -q -- '--cpu-affinity' && AFF=1
    for t in 2 6; do
      rodar "minotaurX bench ${t}thr sem afinidade" "$CPU_BIN" -a minotaurx --benchmark -t "$t" --no-color
      [ -n "$AFF" ] && rodar "minotaurX bench ${t}thr afinidade $MASCARA" "$CPU_BIN" -a minotaurx --benchmark -t "$t" --cpu-affinity "$MASCARA" --no-color
    done
  else
    echo "cpuminer-opt sem --benchmark: pular; medir minotaurX so em pool, com carteira propria e 10+ min (teste manual, fora deste script)."
  fi
else
  echo "sem cpuminer-opt em $BIN: etapa MinotaurX pulada"
fi

titulo "resumo (linhas RESULTADO / Total do log $LOG)"
grep -E 'RESULTADO|Total:|AUTOTESTE|pinning:' "$LOG" || true
temp_bat
command -v termux-wake-unlock >/dev/null 2>&1 && termux-wake-unlock
echo "[$(agora)] rodada terminada. Envie o log: $LOG"
echo "Lembrete GUI/APK (A/B manual, 1 variavel por vez, pausa 120s): arquivos vazios ~/jit e ~/aes ligam JIT/AES no Android;"
echo "config pin=$PIN threads=6; modo fast NAO usar no G54. MinotaurX no GUI: QMINER_PIN=$PIN QMINER_NICE=0 x 10."
