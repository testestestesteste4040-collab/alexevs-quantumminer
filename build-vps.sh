#!/usr/bin/env bash
# Plano B do QuantumMiner: compilar no VPS (x86_64) se o GitHub Actions falhar.
# Gera: APK debug arm64-v8a (com a .so pré-compilada do celular, conferida por sha256)
#       + .so x86_64 compilada do fonte + APK debug x86_64 (cópia do projeto, só para emulador/PC x86_64).
# NÃO executa mineração nem benchmark. Não altera o projeto original: trabalha numa cópia.
#
# Uso:
#   bash build-vps.sh                 # checagem (padrão): não instala nem compila
#   bash build-vps.sh --instalar      # instala JDK 17, CMake, Ninja, Android SDK/NDK em /opt/android-sdk
#   bash build-vps.sh --compilar      # compila (exige --instalar antes)
# Fonte (uma das duas):
#   /root/alexevs/quantumminer/AlexeVS-QuantumMiner-2.2.5-CLOUD-ARM64-CI.zip  (enviado do celular por scp)
#   ou repositório GitHub privado, com token em /root/.github_token  (REPO=dono/alexevs-quantumminer)
set -euo pipefail

BASE=/root/alexevs/quantumminer
ZIP="$BASE/AlexeVS-QuantumMiner-2.2.5-CLOUD-ARM64-CI.zip"
ZIP_SHA=22e4d64658f40e8ac5cd49195f7c11de9028e4cea3d49503e6634c0bef645501
SO_SHA=6adac3c68ddd2ecd73ec51808e8be9a1d192e0ffe46316143b6216a8609d533c
REPO="${REPO:-testestestesteste4040-collab/alexevs-quantumminer}"
SDK=/opt/android-sdk
NDK_VER=26.1.10909125
GRADLE_VER=8.10.2
GRADLE_HOME_DIR=/opt/gradle-$GRADLE_VER
SWAP_TMP=/swapfile-qminer
MEM_MAX=2300M          # teto de RAM do build (protege CMS e n8n)
MODO="${1:---checar}"

log(){ printf '\n== %s\n' "$*"; }
falha(){ printf '\nERRO: %s\n' "$*" >&2; exit 1; }

checar(){
  log "Checagem (nada é instalado nem alterado)"
  echo "CPU: $(nproc) | RAM livre: $(free -m | awk '/Mem:/{print $7}') MiB | swap: $(free -m | awk '/Swap:/{print $2}') MiB | disco livre: $(df -BG / | awk 'NR==2{print $4}')"
  for c in java cmake ninja unzip git curl; do printf '  %-6s %s\n' "$c" "$(command -v $c || echo 'falta (--instalar)')"; done
  [ -x "$SDK/cmdline-tools/latest/bin/sdkmanager" ] && echo "  SDK: ok em $SDK" || echo "  SDK: falta (--instalar)"
  [ -d "$SDK/ndk/$NDK_VER" ] && echo "  NDK $NDK_VER: ok" || echo "  NDK $NDK_VER: falta (--instalar)"
  [ -x "$GRADLE_HOME_DIR/bin/gradle" ] && echo "  Gradle $GRADLE_VER: ok" || echo "  Gradle $GRADLE_VER: falta (--instalar)"
  if [ -f "$ZIP" ]; then
    s=$(sha256sum "$ZIP" | cut -d' ' -f1); [ "$s" = "$ZIP_SHA" ] && echo "  ZIP: ok (sha256 confere)" || echo "  ZIP: PRESENTE MAS SHA256 DIFERENTE ($s)"
  elif [ -s /root/.github_token ]; then echo "  Fonte: GitHub $REPO (token presente)"
  else echo "  Fonte: FALTA — envie o ZIP do celular (ver fim do script) ou salve um token em /root/.github_token"; fi
  echo "  Contêineres: $(docker ps --format '{{.Names}}:{{.Status}}' | tr '\n' ' ')"
}

instalar(){
  log "Instalando ferramentas (apt + Android SDK)"
  apt-get update -qq
  DEBIAN_FRONTEND=noninteractive apt-get install -y -qq openjdk-17-jdk-headless cmake ninja-build unzip curl git python3 >/dev/null
  mkdir -p "$SDK/cmdline-tools"
  if [ ! -x "$SDK/cmdline-tools/latest/bin/sdkmanager" ]; then
    url=$(curl -fsSL https://dl.google.com/android/repository/repository2-3.xml | python3 -I -c '
import sys,re
x=sys.stdin.read()
m=re.findall(r"commandlinetools-linux-(\d+)_latest\.zip",x)
print("https://dl.google.com/android/repository/commandlinetools-linux-%s_latest.zip"%max(m,key=int))')
    echo "cmdline-tools: $url"
    t=$(mktemp -d); curl -fsSL "$url" -o "$t/ct.zip"; unzip -q "$t/ct.zip" -d "$t"; rm -rf "$SDK/cmdline-tools/latest"; mv "$t/cmdline-tools" "$SDK/cmdline-tools/latest"; rm -rf "$t"
  fi
  export ANDROID_HOME=$SDK ANDROID_SDK_ROOT=$SDK
  yes | "$SDK/cmdline-tools/latest/bin/sdkmanager" --licenses >/dev/null || true
  "$SDK/cmdline-tools/latest/bin/sdkmanager" --install "platforms;android-35" "build-tools;35.0.0" "platform-tools" "ndk;$NDK_VER" >/dev/null
  if [ ! -x "$GRADLE_HOME_DIR/bin/gradle" ]; then
    t=$(mktemp -d); u=https://services.gradle.org/distributions/gradle-$GRADLE_VER-bin.zip
    curl -fsSL "$u" -o "$t/g.zip"; esperado=$(curl -fsSL "$u.sha256")
    [ "$(sha256sum "$t/g.zip" | cut -d' ' -f1)" = "$esperado" ] || falha "sha256 do Gradle não confere"
    unzip -q "$t/g.zip" -d /opt; rm -rf "$t"
  fi
  echo "Instalado. Espaço usado pelo SDK: $(du -sh $SDK | cut -f1)"
}

swap_on(){ if [ ! -f $SWAP_TMP ]; then fallocate -l 2G $SWAP_TMP && chmod 600 $SWAP_TMP && mkswap -q $SWAP_TMP && swapon $SWAP_TMP && echo "swap temporária de 2 GiB ligada"; fi; }
swap_off(){ if [ -f $SWAP_TMP ]; then swapoff $SWAP_TMP 2>/dev/null || true; rm -f $SWAP_TMP; echo "swap temporária removida"; fi; }

compilar(){
  [ -x "$SDK/cmdline-tools/latest/bin/sdkmanager" ] || falha "rode --instalar antes"
  export ANDROID_HOME=$SDK ANDROID_SDK_ROOT=$SDK JAVA_HOME=$(dirname "$(dirname "$(readlink -f "$(command -v java)")")")
  NDK=$SDK/ndk/$NDK_VER; OUT=$BASE/saida/$(date +%Y%m%d_%H%M%S); W=$OUT/fonte; mkdir -p "$W"
  log "Preparando a fonte em $W"
  if [ -f "$ZIP" ]; then
    [ "$(sha256sum "$ZIP" | cut -d' ' -f1)" = "$ZIP_SHA" ] || falha "sha256 do ZIP não confere — não compilo"
    unzip -q "$ZIP" -d "$W"
  elif [ -s /root/.github_token ]; then
    git -c http.extraHeader="Authorization: Bearer $(cat /root/.github_token)" clone -q --depth 1 "https://github.com/$REPO.git" "$W/repo"
  else falha "sem fonte (ZIP ou token do GitHub)"; fi
  AND=$(find "$W" -maxdepth 4 -type d -name android -exec test -f '{}/settings.gradle.kts' -o -f '{}/settings.gradle' ';' -print | head -1)
  [ -n "$AND" ] || falha "pasta android não encontrada"
  echo "projeto: $AND"
  # Remove só na cópia a gambiarra do aapt2 do celular
  sed -i '/^android.aapt2FromMavenOverride=/d' "$AND/gradle.properties" 2>/dev/null || true
  echo "sdk.dir=$SDK" > "$AND/local.properties"
  PRE="$AND/app/src/main/jniLibs/arm64-v8a/libalexevs_qminer.so"
  [ "$(sha256sum "$PRE" | cut -d' ' -f1)" = "$SO_SHA" ] || falha "a .so pré-compilada no fonte não é a esperada"

  trap swap_off EXIT; swap_on
  # Tudo pesado roda com teto de memória, prioridade baixa e 1 worker
  limite(){ systemd-run --quiet --scope -p MemoryMax=$MEM_MAX -p CPUWeight=20 nice -n 15 ionice -c3 "$@"; }

  log "1/3 Compilando .so x86_64 do fonte (NDK $NDK_VER)"
  limite cmake -S "$AND/app/src/main/cpp" -B "$OUT/build-x86_64" -G Ninja \
    -DCMAKE_TOOLCHAIN_FILE="$NDK/build/cmake/android.toolchain.cmake" -DANDROID_NDK="$NDK" \
    -DANDROID_ABI=x86_64 -DANDROID_PLATFORM=android-26 -DCMAKE_BUILD_TYPE=Release -DARCH=default >/dev/null
  limite ninja -C "$OUT/build-x86_64" -j1 alexevs_qminer
  SO64=$(find "$OUT/build-x86_64" -name libalexevs_qminer.so | head -1)
  "$NDK/toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-readelf" -h "$SO64" | grep -E 'Class|Machine'
  "$NDK/toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-nm" -D --defined-only "$SO64" | grep -c 'Java_lat_alexevs_qminer_RandomXNative_benchmark' | xargs echo "símbolos JNI:"
  cp "$SO64" "$OUT/libalexevs_qminer-x86_64.so"

  GR="$GRADLE_HOME_DIR/bin/gradle"; GOPTS="--no-daemon --max-workers=1 --console=plain -Dorg.gradle.jvmargs=-Xmx1200m -Dkotlin.compiler.execution.strategy=in-process"
  log "2/3 APK debug arm64-v8a (com a .so do celular)"
  (cd "$AND" && limite "$GR" $GOPTS assembleDebug)
  A=$(find "$AND/app/build/outputs/apk/debug" -name '*.apk' | head -1); cp "$A" "$OUT/qminer-debug-arm64-v8a.apk"
  verificar_apk "$OUT/qminer-debug-arm64-v8a.apk" arm64-v8a "$SO_SHA"

  log "3/3 APK debug x86_64 (cópia separada do projeto)"
  X="$OUT/fonte-x86_64"; cp -a "$AND" "$X"; rm -rf "$X/app/build" "$X/.gradle"
  mkdir -p "$X/app/src/main/jniLibs/x86_64"; cp "$SO64" "$X/app/src/main/jniLibs/x86_64/"
  rm -rf "$X/app/src/main/jniLibs/arm64-v8a"
  # troca os abiFilters só nesta cópia
  sed -i "s/\"arm64-v8a\"/\"x86_64\"/g" "$X/app/build.gradle.kts"
  (cd "$X" && limite "$GR" $GOPTS assembleDebug)
  A=$(find "$X/app/build/outputs/apk/debug" -name '*.apk' | head -1); cp "$A" "$OUT/qminer-debug-x86_64.apk"
  verificar_apk "$OUT/qminer-debug-x86_64.apk" x86_64 "$(sha256sum "$SO64" | cut -d' ' -f1)"

  (cd "$OUT" && sha256sum *.apk *.so > SHA256SUMS)
  log "PRONTO em $OUT"; cat "$OUT/SHA256SUMS"; cat "$OUT"/relatorio-*.txt
}

verificar_apk(){ # apk abi sha_esperado
  local apk=$1 abi=$2 sha=$3 t; t=$(mktemp -d); local AAPT=$SDK/build-tools/35.0.0/aapt2 SIG=$SDK/build-tools/35.0.0/apksigner
  { echo "APK: $(basename "$apk") | $(du -h "$apk" | cut -f1) | sha256 $(sha256sum "$apk" | cut -d' ' -f1)"
    unzip -l "$apk" | grep -E "lib/$abi/libalexevs_qminer.so|classes.dex|AndroidManifest.xml"
    unzip -q -o "$apk" "lib/$abi/libalexevs_qminer.so" -d "$t"
    s=$(sha256sum "$t/lib/$abi/libalexevs_qminer.so" | cut -d' ' -f1); [ "$s" = "$sha" ] && echo ".so empacotada: sha256 CONFERE ($s)" || { echo ".so empacotada: sha256 DIFERENTE ($s)"; exit 1; }
    "$AAPT" dump badging "$apk" | grep -E '^(package|sdkVersion|targetSdkVersion|native-code)'
    "$SIG" verify --print-certs "$apk" | head -3; } | tee "$(dirname "$apk")/relatorio-$abi.txt"
  rm -rf "$t"
}

case "$MODO" in
  --checar) checar
    cat <<'EOF'

Para enviar o ZIP do celular (Termux), um comando:
  scp "/sdcard/Download/AlexeVS-QuantumMiner-2.2.5-CLOUD-ARM64-CI.zip" root@162.246.19.74:/root/alexevs/quantumminer/
EOF
  ;;
  --instalar) instalar ;;
  --compilar) compilar ;;
  *) falha "uso: $0 [--checar|--instalar|--compilar]" ;;
esac
