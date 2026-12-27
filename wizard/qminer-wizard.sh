#!/usr/bin/env bash
# Assistente de configuração e instalação do AlexeVS QuantumMiner (Linux x86_64/ARM64 e Termux).
# Uso: bash qminer-wizard.sh [--dir PASTA_DOS_BINARIOS] [--prefix DESTINO] [--servico] [--sim]
#   --dir      onde estão qminer-gui / qminer / cpuminer-opt (padrão: a pasta deste script)
#   --prefix   onde instalar (padrão: ~/.local/share/qminer; no Termux: ~/qminer)
#   --servico  oferece criar o serviço systemd de usuário (nunca habilitado sozinho)
#   --sim      aceita os padrões sem perguntar (exige QMINER_CARTEIRA no ambiente)
# Não minera, não conecta em pool e não inicia nada: só configura, instala e roda o autoteste.
set -euo pipefail
AQUI="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ORIGEM="$AQUI"; PREFIXO=""; SERVICO=0; SIM=0
while [ $# -gt 0 ]; do case "$1" in
  --dir) ORIGEM="$2"; shift 2;; --prefix) PREFIXO="$2"; shift 2;; --servico) SERVICO=1; shift;; --sim) SIM=1; shift;;
  -h|--help) sed -n 2,9p "$0"; exit 0;; *) echo "opção desconhecida: $1" >&2; exit 2;; esac; done

TERMUX=0; [ -d /data/data/com.termux ] && TERMUX=1
[ -n "$PREFIXO" ] || { [ $TERMUX = 1 ] && PREFIXO="$HOME/qminer" || PREFIXO="$HOME/.local/share/qminer"; }
CFG="$HOME/.qminer-gui.json"
ARQ="$(uname -m)"; NPROC="$(nproc 2>/dev/null || echo 1)"
falha(){ echo "ERRO: $*" >&2; exit 1; }
ler(){ # ler "pergunta" "padrão" -> resposta em $R
  local p="$1" d="${2:-}"; if [ $SIM = 1 ]; then R="$d"; return; fi
  read -r -p "$p${d:+ [$d]}: " R || R=""; R="${R:-$d}"; }
sim_nao(){ [ $SIM = 1 ] && return 1; local r; read -r -p "$1 [s/N]: " r || r=""; [[ "$r" =~ ^[sSyY] ]]; }

echo "== AlexeVS QuantumMiner — assistente ($ARQ$([ $TERMUX = 1 ] && echo ', Termux'))"
[ -x "$ORIGEM/qminer-gui" ] || falha "qminer-gui não encontrado em $ORIGEM (use --dir)"

# 1) algoritmo
echo; echo "1) Algoritmo"; echo "   1) RandomX (Monero) — motor próprio"; echo "   2) MinotaurX (ZPool etc.) — motor cpuminer-opt (só Linux desktop)"
ler "Escolha" "1"; case "$R" in 1) ALGO="rx/0";; 2) ALGO="minotaurx";; *) falha "opção inválida";; esac
if [ "$ALGO" = minotaurx ]; then
  [ $TERMUX = 1 ] && falha "minotaurx ainda não tem controle de bateria/temperatura no Android: use RandomX no celular"
  [ -x "$ORIGEM/cpuminer-opt" ] || [ -x "$ORIGEM/cpuminer" ] || falha "motor cpuminer-opt não encontrado em $ORIGEM"
fi

# 2) pool
echo; echo "2) Pool (host:porta, sem TLS)"
if [ "$ALGO" = rx/0 ]; then POOL_PAD="gulf.moneroocean.stream:10001"; echo "   sugestões: gulf.moneroocean.stream:10001 | pool.supportxmr.com:3333 | pool.hashvault.pro:80"
else POOL_PAD="minotaurx.na.mine.zpool.ca:7019"; echo "   sugestão: minotaurx.na.mine.zpool.ca:7019"; fi
ler "Pool" "$POOL_PAD"; POOL="$R"
[[ "$POOL" =~ ^[A-Za-z0-9.-]{1,253}:[0-9]{1,5}$ ]] || falha "pool deve ser host:porta (letras, números, ponto e hífen)"
PORTA="${POOL##*:}"; [ "$PORTA" -ge 1 ] && [ "$PORTA" -le 65535 ] || falha "porta inválida"

# 3) carteira
echo; echo "3) Sua carteira (onde você recebe). Confira com cuidado: erro de digitação perde o pagamento."
CART="${QMINER_CARTEIRA:-}"; [ -n "$CART" ] || { ler "Carteira" ""; CART="$R"; }
if [ "$ALGO" = rx/0 ]; then
  [[ "$CART" =~ ^[48][1-9A-HJ-NP-Za-km-z]{94}$|^[48][1-9A-HJ-NP-Za-km-z]{105}$ ]] || falha "carteira Monero inválida (95 ou 106 caracteres, começa com 4 ou 8)"
  SENHA_PAD="$(hostname 2>/dev/null | tr -cd 'A-Za-z0-9._-' | cut -c1-30)"; SENHA_PAD="${SENHA_PAD:-qminer}"
else
  [[ "$CART" =~ ^[A-Za-z0-9]{20,64}$ ]] || falha "carteira inválida (20 a 64 letras/números)"
  SENHA_PAD="c=DGB"; echo "   A senha da ZPool escolhe a moeda de pagamento (ex.: c=DGB, c=BTC). Confirme na ZPool que ela é aceita."
fi

# 4) nome / senha, threads, limites
echo; echo "4) Ajustes"
ler "Nome do aparelho (RandomX) ou senha da pool (MinotaurX)" "$SENHA_PAD"; SENHA="$R"
[[ "$SENHA" =~ ^[A-Za-z0-9._:=,-]{1,64}$ ]] || falha "senha/nome: use letras, números e . _ - : = , (até 64)"
TH_PAD=$(( NPROC > 1 ? NPROC / 2 : 1 )); [ $TERMUX = 1 ] && TH_PAD=1
ler "Threads (1 a $NPROC)" "$TH_PAD"; TH="$R"; [[ "$TH" =~ ^[0-9]+$ ]] && [ "$TH" -ge 1 ] && [ "$TH" -le "$NPROC" ] || falha "threads deve estar entre 1 e $NPROC"
# Pin de núcleos: se o kernel expõe cpu_capacity diferente entre núcleos (big.LITTLE), sugere a lista
# dos maiores p/ os menores (ex.: Moto G54 -> 6,7,0,1,2,3). Sem heterogeneidade, padrão vazio (SO escolhe).
PIN_PAD="$(python3 -I - <<'PYEOF' 2>/dev/null || true
import glob,re
caps=[]
for f in glob.glob('/sys/devices/system/cpu/cpu[0-9]*/cpu_capacity'):
    try: caps.append((int(open(f).read()), int(re.search(r'cpu(\d+)',f).group(1))))
    except Exception: pass
if caps and len({c for c,_ in caps})>1:
    print(','.join(str(i) for _,i in sorted(caps,reverse=True)))
PYEOF
)"
[ -n "$PIN_PAD" ] && echo "   núcleos heterogêneos detectados (big.LITTLE): pin sugerido $PIN_PAD"
ler "Pin de núcleos (vazio = SO escolhe)" "$PIN_PAD"; PIN="$R"
[[ -z "$PIN" || "$PIN" =~ ^[0-9]+(,[0-9]+)*$ ]] || falha "pin deve ser lista de núcleos, ex.: 6,7,0,1,2,3"
MAXT=0; DIF=0; BAT=50; SEMBAT=false
if [ $TERMUX = 1 ]; then MAXT=40; DIF=2000; echo "   Termux: temperatura máxima 40 °C e dificuldade fixa 2000 (padrões do projeto)."
  ler "Temperatura máxima °C (0 = sem limite)" "$MAXT"; MAXT="$R"; [[ "$MAXT" =~ ^[0-9]+$ ]] || falha "temperatura inválida"
  command -v termux-battery-status >/dev/null || echo "   Aviso: sem termux-api, o programa pedirá confirmação para minerar sem leitura de bateria."
fi

# 5) grava a configuração (mesmo formato do GUI)
python3 -I - "$CFG" "$ALGO" "$POOL" "$CART" "$SENHA" "$TH" "$MAXT" "$BAT" "$DIF" "$SEMBAT" "$PIN" <<'PY'
import json,sys,os
p,algo,pool,cart,senha,th,maxt,bat,dif,sem,pin=sys.argv[1:]
d=dict(algo=algo,pool=pool,carteira=cart,senha=senha,threads=int(th),duty=100,max_temp=float(maxt),bat_min=float(bat),dif_fixa=int(dif),sem_leitura_bateria_ok=(sem=="true"),pin=pin,modo="light")
fd=os.open(p,os.O_WRONLY|os.O_CREAT|os.O_TRUNC,0o600); os.write(fd,json.dumps(d,indent=2).encode()); os.close(fd)
PY
echo; echo "Configuração gravada em $CFG (permissão 600)."

# 6) instala
echo; echo "5) Instalação em $PREFIXO"
mkdir -p "$PREFIXO/bin"
for f in qminer-gui qminer cpuminer-opt cpuminer; do [ -x "$ORIGEM/$f" ] && install -m 755 "$ORIGEM/$f" "$PREFIXO/bin/$f"; done
for f in CREDITOS.md LEIAME.md README.md; do [ -f "$ORIGEM/$f" ] && cp "$ORIGEM/$f" "$PREFIXO/"; done
[ -d "$ORIGEM/licencas" ] && cp -r "$ORIGEM/licencas" "$PREFIXO/"
cat > "$PREFIXO/qminer-start" <<L
#!/usr/bin/env bash
# Abre a interface do QuantumMiner. A mineração só começa quando você toca em "Iniciar".
cd "$PREFIXO/bin" && exec ./qminer-gui --no-browser "\$@"
L
chmod 755 "$PREFIXO/qminer-start"
echo "   Instalados: $(ls "$PREFIXO/bin" | tr '\n' ' ')"

# 7) serviço (opcional, nunca habilitado sozinho)
if [ $SERVICO = 1 ] && [ $TERMUX = 0 ] && command -v systemctl >/dev/null && sim_nao "Criar serviço systemd de usuário (não será habilitado nem iniciado)?"; then
  mkdir -p "$HOME/.config/systemd/user"
  printf '[Unit]\nDescription=AlexeVS QuantumMiner (interface local)\n[Service]\nExecStart=%s/qminer-start\nNice=10\n[Install]\nWantedBy=default.target\n' "$PREFIXO" > "$HOME/.config/systemd/user/qminer.service"
  echo "   Criado ~/.config/systemd/user/qminer.service. Para ligar: systemctl --user start qminer"
fi

# 8) autoteste (sem rede)
echo; echo "6) Autoteste RandomX (sem rede)"
"$PREFIXO/bin/qminer-gui" --selftest || falha "autoteste falhou: não use este binário"
[ -x "$PREFIXO/bin/qminer" ] && "$PREFIXO/bin/qminer" --selftest | tail -1

echo; echo "Pronto. Para abrir: $PREFIXO/qminer-start   e acesse http://127.0.0.1:8088"
echo "Antes de minerar: leia o LEIAME, confira a carteira e acompanhe temperatura/bateria."
