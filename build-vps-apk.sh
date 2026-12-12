#!/usr/bin/env bash
# Compila o APK do QuantumMiner (android/) no VPS. Uso: bash build-vps-apk.sh [--publicar DIR]
#   --publicar DIR  copia o APK para DIR (ex.: pasta servida pelo Caddy) com nome versionado + sha256
set -euo pipefail
SDK=/opt/android-sdk; NDK_VER=27.2.12479018; GRADLE_VER=8.10.2
REPO="${REPO:-testestestesteste4040-collab/alexevs-quantumminer}"; SRC=/root/qminer
PUB=""; [ "${1:-}" = "--publicar" ] && PUB="${2:?informe DIR}"
log(){ printf '\n== %s\n' "$*"; }

log "Ferramentas"
command -v java >/dev/null || { apt-get update -qq; DEBIAN_FRONTEND=noninteractive apt-get install -y -qq openjdk-17-jdk-headless unzip curl git; }
if [ ! -x "$SDK/cmdline-tools/latest/bin/sdkmanager" ]; then
  mkdir -p "$SDK/cmdline-tools"; t=$(mktemp -d)
  curl -fsSL https://dl.google.com/android/repository/commandlinetools-linux-11076708_latest.zip -o "$t/c.zip"
  unzip -q "$t/c.zip" -d "$t"; mv "$t/cmdline-tools" "$SDK/cmdline-tools/latest"; rm -rf "$t"
fi
[ -d "$SDK/ndk/$NDK_VER" ] && [ -d "$SDK/platforms/android-34" ] || \
  yes | "$SDK/cmdline-tools/latest/bin/sdkmanager" --sdk_root="$SDK" "platforms;android-34" "build-tools;34.0.0" "ndk;$NDK_VER" "cmake;3.22.1" >/dev/null
if [ ! -x "/opt/gradle-$GRADLE_VER/bin/gradle" ]; then
  t=$(mktemp -d); curl -fsSL "https://services.gradle.org/distributions/gradle-$GRADLE_VER-bin.zip" -o "$t/g.zip"; unzip -q "$t/g.zip" -d /opt; rm -rf "$t"
fi

log "Código"
if [ -d "$SRC/.git" ]; then git -C "$SRC" pull -q --ff-only
else
  TOK=""; [ -s /root/.github_token ] && TOK="$(tr -d '\n' < /root/.github_token)@"
  git clone -q "https://${TOK}github.com/$REPO" "$SRC"
fi
git -C "$SRC" remote set-url origin "https://github.com/$REPO"   # não deixa o token gravado no .git

log "Compilando (teto de RAM 2300M, 1 worker: protege CMS e n8n)"
cd "$SRC/android"; echo "sdk.dir=$SDK" > local.properties
systemd-run --scope -q -p MemoryMax=2300M env ANDROID_HOME="$SDK" "/opt/gradle-$GRADLE_VER/bin/gradle" --no-daemon --max-workers=1 -q :app:assembleDebug
APK=app/build/outputs/apk/debug/app-debug.apk
[ -s "$APK" ] || { echo "ERRO: APK não gerado" >&2; exit 1; }
VER=$(grep -oP "versionName '\K[^']+" app/build.gradle)
echo "APK: $SRC/android/$APK ($(du -h "$APK" | cut -f1)) sha256 $(sha256sum "$APK" | cut -d' ' -f1)"

if [ -n "$PUB" ]; then
  mkdir -p "$PUB"; N="QuantumMiner-$VER-debug.apk"; cp "$APK" "$PUB/$N"
  (cd "$PUB" && sha256sum "$N" > "$N.sha256"); echo "Publicado em $PUB/$N"
fi
