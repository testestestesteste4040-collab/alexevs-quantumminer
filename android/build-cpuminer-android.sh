#!/usr/bin/env bash
# Compila o cpuminer-opt (GPLv2, https://github.com/JayDDee/cpuminer-opt, v26.1) para Android arm64 e copia como
# android/app/src/main/jniLibs/arm64-v8a/libcpuminer.so (motor MinotaurX do APK). O binário não é versionado (*.so no .gitignore).
# Mudanças em relação ao original: m7m removido (precisa de GMP) e libcurl estática sem SSL (a pool é stratum+tcp).
# Uso: NDK=/opt/android-sdk/ndk/27.2.12479018 bash android/build-cpuminer-android.sh
set -euo pipefail
NDK="${NDK:-/opt/android-sdk/ndk/27.2.12479018}"; TC="$NDK/toolchains/llvm/prebuilt/linux-x86_64/bin"
W="$(mktemp -d)"; OUT="$(cd "$(dirname "$0")" && pwd)/app/src/main/jniLibs/arm64-v8a"; mkdir -p "$OUT"
cd "$W"
git clone -q --depth 1 --branch curl-8_11_1 https://github.com/curl/curl curl
cmake -S curl -B curl-b -G Ninja -DCMAKE_TOOLCHAIN_FILE="$NDK/build/cmake/android.toolchain.cmake" -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-26 \
  -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=OFF -DBUILD_STATIC_LIBS=ON -DBUILD_CURL_EXE=OFF -DBUILD_TESTING=OFF -DHTTP_ONLY=ON \
  -DCURL_ENABLE_SSL=OFF -DCURL_USE_OPENSSL=OFF -DCURL_USE_LIBPSL=OFF -DCURL_USE_LIBSSH2=OFF -DUSE_NGHTTP2=OFF -DCURL_ZLIB=OFF -DCURL_BROTLI=OFF -DCURL_ZSTD=OFF \
  -DCURL_DISABLE_LDAP=ON -DCURL_USE_LIBIDN2=OFF -DUSE_LIBIDN2=OFF -DCMAKE_INSTALL_PREFIX="$W/prefix" -DCMAKE_POSITION_INDEPENDENT_CODE=ON
cmake --build curl-b -j"$(nproc)" && cmake --install curl-b
git clone -q --depth 1 https://github.com/JayDDee/cpuminer-opt cpu && cd cpu
printf '#include "algo-gate-api.h"\nbool register_m7m_algo( algo_gate_t *gate ) { return false; }\n' > algo/m7m/m7m.c
sed -i 's/ -lgmp//' Makefile.am
./autogen.sh
export CC="$TC/aarch64-linux-android26-clang" AR="$TC/llvm-ar" RANLIB="$TC/llvm-ranlib"
# A/B de flags sem editar o script: QMINER_CPU_CFLAGS="-O3 -march=armv8.2-a+crypto -flax-vector-conversions -fPIE -w" bash android/build-cpuminer-android.sh
# Padrao = o de sempre (-O2). So trocar o padrao depois de medir no aparelho (hashrate + temperatura).
CPU_CFLAGS="${QMINER_CPU_CFLAGS:--O2 -march=armv8-a+crypto+sha2+aes -flax-vector-conversions -fPIE -w}"
echo "cpuminer-opt CFLAGS: $CPU_CFLAGS"
CFLAGS="$CPU_CFLAGS" LDFLAGS="-pie -L$W/prefix/lib" CPPFLAGS="-I$W/prefix/include" \
  ./configure --host=aarch64-linux-android --with-curl="$W/prefix"
sed -i 's/ -lgmp//g' Makefile
rm -f dummy.o cpuminer-dummy.o
make -j"$(nproc)" CXX="$TC/aarch64-linux-android26-clang++ -static-libstdc++"
"$TC/llvm-strip" -o "$OUT/libcpuminer.so" cpuminer
sha256sum "$OUT/libcpuminer.so"
