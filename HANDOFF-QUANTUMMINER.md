# HANDOFF TÉCNICO — AlexeVS QuantumMiner (estado em 11/12/2026)

Fonte: handoff do Daniel, montado com o ChatGPT no Moto G54 e colado na conversa com o Claude em 11/12/2026, acrescido das verificações e recomendações do Claude (seção 20). Este é o documento de continuidade do minerador. O Handoff Mestre 2.1, seção 2, aponta para cá.

## 1. Resumo
- Objetivo: construir e validar o app Android AlexeVS QuantumMiner usando **só o Moto G54**, porque o i7-3770 parou de funcionar.
- Stack: Kotlin, Jetpack Compose, C++17 via JNI, RandomX upstream v2.0.1, ARM64 (arm64-v8a), API mínima 26, Gradle e AGP, CMake, Ninja, Android NDK.
- `libalexevs_qminer.so` foi **compilada** para Android ARM64 e **integrada** em `jniLibs`.
- **Bloqueio:** o Gradle falha em `:app:processDebugResources` porque usa um AAPT2 antigo do Termux. A correção global foi preparada, mas a execução **não foi confirmada**.

| Componente | Estado |
|---|---|
| ZIP original, integridade SHA-256, código extraído | Recuperado e conferido |
| RandomX v2.0.1 | Configurado |
| NDK ARM64, CMake e Ninja Linux ARM64 | Instalados e testados |
| Biblioteca JNI (ELF AArch64, símbolos) | Compilada e validada |
| Biblioteca em jniLibs | Integrada |
| Gradle, SDK API 35 | Executável / detectado |
| AAPT2 ARM64 alternativo | Testado com API 35 |
| Correção global do AAPT2 | **Pendente de confirmação** |
| APK Debug, instalação, teste JNI, RandomX Light | **Pendentes** |
| RandomX Fast no telefone | **Não executar** |
| Mineração em pool, shares, rentabilidade | **Não implementado / não comprovado** |

## 2. Hardware e segurança do Moto G54
- XT2343-1 (CANCUNF), Android 15, kernel 5.10.240, ARM64, 8 núcleos (6× Cortex-A55 + 2× Cortex-A78), ≈7,4 GiB de RAM, ≈5,6 GiB de swap.
- Última leitura: bateria 60% descarregando, 35 °C, saúde GOOD, 813 ciclos, ≈2,7 GiB livres. Leituras anteriores: 26–27% e até 38 °C, com bastante swap.
- Regras:
  - Compilações longas só no carregador.
  - Não compilar quente nem descarregando.
  - Nada pesado abaixo de 50% de bateria.
  - Sem mineração de produção no telefone.
  - **Nunca rodar o benchmark Fast nele.**

## 3. Pacote original
- `AlexeVS-QuantumMiner-2.2.5-CLOUD-ARM64-CI.zip`: 74.729 bytes, SHA-256 `22e4d64658f40e8ac5cd49195f7c11de9028e4cea3d49503e6634c0bef645501`. É código-fonte, configurações, docs, CMS, deploy e CI, **não um APK**.
- Extraído em `/sdcard/Download/AlexeVS-QuantumMiner-2.2.5-CLOUD-ARM64-CI/`. Pasta interna `AlexeVS-QuantumMiner-2.2.4-ARM64-WASM-CMS-PATCH`, projeto Android em `.../android`.
- Versões divergentes: ZIP 2.2.5, pasta 2.2.4, `versionName "2.2.4-arm64-source"` (versionCode 24), README cita 2.1. **Reconciliar antes de publicar; não alterar agora.**
- Confirmado pelo Claude em 11/12: **não há cópia no VPS.** O pacote existe só no celular.

## 4. XMRig oficial (referência, preservar)
- No celular: `~/.alexevs-miner/xmrig`, v6.27.0, commit `be97bc8`, repositório limpo, RandomX e `jit_compiler_a64.cpp` presentes, `build/xmrig` com ≈19 MB.
- No VPS: `xmrig 6.25.0+dfsg-1` do apt (amd64), instalado por Daniel em 11/12/2026 às 15:55 UTC para um teste `--bench=1M --randomx-mode=light --threads=1`. Não está rodando e não tem pool configurada.
- O módulo JNI do QuantumMiner **não substitui** o XMRig.

## 5. Arquitetura Android
- Namespace e applicationId `lat.alexevs.qminer`; compileSdk 35, minSdk 26, targetSdk 34; ABI arm64-v8a; Java/Kotlin 17; Compose.
- Dependências: AndroidX Core 1.13.1, Activity Compose 1.9.1, Compose BOM 2024.06.00, Material3, Coroutines 1.8.1.
- Build: AGP 8.6.1, Kotlin 2.0.0, Gradle 8.10.2.

## 6. RandomX JNI
- Arquivos: `android/app/src/main/cpp/miner_jni.cpp` e `CMakeLists.txt`. RandomX `tevador/RandomX` v2.0.1, build portátil ARM64.
- `benchmarkLight`: cache de ≈256 MB, uma VM, rodadas limitadas; retorna H/s e o prefixo do hash.
- `benchmarkFast`: dataset de ≈2,03 GiB, inicialização multithread, VMs por trabalhador. **Proibido no Moto G54.**
- Revisar antes de qualquer teste:
  - exceções e alocação segura;
  - liberação garantida de recursos (RAII) e cancelamento;
  - limite de threads e controles térmico e de memória;
  - fallback de páginas grandes para normais e falhas de inicialização;
  - **possível desalinhamento na divisão do dataset entre trabalhadores**.
- É um **benchmark**, não um minerador Stratum. Não há evidência de pool, autenticação, jobs, shares, recompensas ou pagamentos.

## 7. NDK ARM64
- Os NDKs x86_64 (28.2.13676358 e 26.1.10909125) não rodam no Ubuntu ARM64; foram preservados.
- NDK oficial r31 Beta1 Linux ARM64 (`31.0.16996043-beta1`), SHA-1 `be1d2d5505fcee614bb81e43b77abf06b8751be3`, em `/home/alexevs/sdk/android/ndk-arm64-test/android-ndk-r31-beta1`.
- Toolchain `.../toolchains/llvm/prebuilt/linux-arm64`, Clang 23.0.1. Teste mínimo de compilação OK.

## 8. CMake e Ninja
- Ubuntu 26.04.1 ARM64 em PRoot no Termux: CMake 4.2.3 (`/usr/bin/cmake`) e Ninja 1.13.2 (`/usr/bin/ninja`), executáveis Linux com `/lib/ld-linux-aarch64.so.1`.
- **Não usar o CMake do Termux dentro do Ubuntu**: o do Termux é binário Android, o do Ubuntu é binário Linux.

## 9. Compilação nativa (concluída)
```
/usr/bin/cmake -S "$PROJECT" -B "$BUILD" -G Ninja \
  -DCMAKE_MAKE_PROGRAM=/usr/bin/ninja \
  -DCMAKE_TOOLCHAIN_FILE="$NDK/build/cmake/android.toolchain.cmake" \
  -DANDROID_NDK="$NDK" -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-26 \
  -DANDROID_USE_LEGACY_TOOLCHAIN_FILE=FALSE -DCMAKE_BUILD_TYPE=Release -DARCH=default
/usr/bin/ninja -C /home/alexevs/build/qminer-arm64-config -j1 alexevs_qminer
```
- Resultado: `[3/3] Linking CXX shared library libalexevs_qminer.so`, ≈5,1 MB, ELF64 AArch64 API 26.
- Build ID `c9ec874de8ba08abc8be3727ced118993ae6066f`.
- Dependências: liblog, libm, libdl, libc. A libc++ está ligada estaticamente.
- Símbolos JNI: `Java_lat_alexevs_qminer_RandomXNative_benchmarkFast` e `Java_lat_alexevs_qminer_RandomXNative_benchmarkLight`.

## 10. Integração JNI
- Biblioteca em `android/app/src/main/jniLibs/arm64-v8a/libalexevs_qminer.so`, SHA-256 `6adac3c68ddd2ecd73ec51808e8be9a1d192e0ffe46316143b6216a8609d533c` (igual à origem).
- `RandomXNative.kt` (pacote `lat.alexevs.qminer`) usa `System.loadLibrary("alexevs_qminer")`:
  - `benchmarkLight(key, input, rounds): String`
  - `benchmarkFast(key, input, roundsPerThread, threadCount): String`
- Gradle do app: backup em `build.gradle.kts.backup-before-prebuilt-jni`. Foram removidos `ndkVersion` e os dois blocos `externalNativeBuild`. Estratégia atual: `.so` pré-compilada.

## 11. SDK Android
- Caminho: `ANDROID_HOME=/data/data/com.termux/files/home/android-sdk`, com `ANDROID_SDK_ROOT=$ANDROID_HOME`.
- Componentes: cmdline-tools/latest, build-tools 35.0.0 e 34.0.0, platform-tools, platforms/android-35 (android.jar ≈26 MB, Platform 15 API 35 rev. 2), licenças.
- Os binários x86_64 do SDK não rodam no G54. O SDK original foi preservado.

## 12. Bloqueio do AAPT2
- Gradle: `/data/data/com.termux/files/home/.gradle/wrapper/dists/gradle-8.10.2-all/7iv73wktx1xtkvlq19urqw1wm/gradle-8.10.2/bin/gradle`, com `GRADLE_USER_HOME=/data/data/com.termux/files/home/.gradle`.
- Erro: `:app:processDebugResources`, `AAPT: error: failed to load include path .../android-35/android.jar`.
- Causa: o `/data/data/com.termux/files/usr/bin/aapt2` (2.19 do Termux) não lê os mapas de recursos da API 35 (`illegal map type 'string' (22)`).
- Alternativa: `ReVanced/aapt2` v1.1.0 `aapt2-arm64-v8a` (4.693.752 bytes, https://github.com/ReVanced/aapt2/releases/download/v1.1.0/aapt2-arm64-v8a) em `/tmp/aapt2-test/aapt2`. Versão `2.19-79ebfc-dd905e`. `dump resources` do android.jar 35 deu `RESULTADO=0`.

## 13. Configuração local × global
- `android/gradle.properties` (projeto): `android.aapt2FromMavenOverride=/tmp/aapt2-test/aapt2`, confirmado.
- `~/.gradle/gradle.properties` (global) ainda aponta para o aapt2 do Termux e **prevalece**, como mostra o log.
- Correção instruída (backup em `gradle.properties.backup-aapt2` e troca para o aapt2 novo), **sem confirmação de execução**.

## 14. Próximo passo exato (no Moto G54, no carregador e com mais de 50% de bateria)
```
cd "/sdcard/Download/AlexeVS-QuantumMiner-2.2.5-CLOUD-ARM64-CI/AlexeVS-QuantumMiner-2.2.4-ARM64-WASM-CMS-PATCH/android"
GLOBAL="/data/data/com.termux/files/home/.gradle/gradle.properties"
cp -p "$GLOBAL" "$GLOBAL.backup-aapt2"
python3 - <<'PY'
from pathlib import Path
p = Path("/data/data/com.termux/files/home/.gradle/gradle.properties")
lines = p.read_text().splitlines(); key = "android.aapt2FromMavenOverride="; value = "/tmp/aapt2-test/aapt2"
m = [i for i, l in enumerate(lines) if l.startswith(key)]
if len(m) > 1: raise SystemExit("ERRO: propriedade duplicada.")
if m: lines[m[0]] = key + value
else: lines.append(key + value)
p.write_text("\n".join(lines) + "\n"); print("Configuração global corrigida.")
PY
grep -n aapt2FromMavenOverride "$GLOBAL"; grep -n aapt2FromMavenOverride gradle.properties
export ANDROID_HOME="/data/data/com.termux/files/home/android-sdk" ANDROID_SDK_ROOT="/data/data/com.termux/files/home/android-sdk" GRADLE_USER_HOME="/data/data/com.termux/files/home/.gradle"
GRADLE="/data/data/com.termux/files/home/.gradle/wrapper/dists/gradle-8.10.2-all/7iv73wktx1xtkvlq19urqw1wm/gradle-8.10.2/bin/gradle"
"$GRADLE" --stop
"$GRADLE" --no-daemon --max-workers=1 --console=plain assembleDebug
```
**Atenção (seção 20, item 1):** antes, mover o aapt2 de `/tmp` para um caminho permanente.

## 15. Validação do APK
```
APK="app/build/outputs/apk/debug/app-debug.apk"; ls -lh "$APK"; sha256sum "$APK"
unzip -l "$APK" | grep -E 'lib/arm64-v8a/libalexevs_qminer.so|classes.dex|AndroidManifest.xml'
mkdir -p /tmp/qminer-apk-check && unzip -o "$APK" lib/arm64-v8a/libalexevs_qminer.so -d /tmp/qminer-apk-check
sha256sum /tmp/qminer-apk-check/lib/arm64-v8a/libalexevs_qminer.so   # esperado 6adac3c6...609d533c
```
- Conferir também applicationId, versão, ABI, assinatura debug, Manifest e bibliotecas.
- O APK existir **não comprova** mineração.

## 16. Testes depois do APK
1. Instalar no G54 e abrir.
2. Confirmar que a `.so` carrega, sem `UnsatisfiedLinkError`.
3. Só testes leves e controlados (Light com cautela, ≈256 MB).
4. Medir temperatura, memória e estabilidade, documentando as condições.
5. **Antes**, revisar a UI e as chamadas JNI para impedir execução automática ou sem limite.

## 17. Roadmap
- **A — APK:** AAPT2 global, confirmar o AAPT2 ARM64, assembleDebug, validar conteúdo e assinatura, conferir o SHA-256 da `.so`.
- **B — Auditoria JNI:** alocações, RAII, exceções, cancelamento, limite de threads, proteção térmica e de memória, fallback de páginas, alinhamento do dataset, testes nativos.
- **C — Mineração real:** protocolo de pool, cliente Stratum, jobs, submissão e validação de shares, reconexão, credenciais seguras, métricas, logs, pool autorizada.
- **D — Integração AlexeVS:** Mining Manager, monitoramento distribuído, métricas no painel Android, comandos autenticados, separação admin × mineradoras, servidores ARM64/x86_64.
- **E — Economia:** hashrate real, energia, temperatura, shares aceitas, receita bruta, custos, lucro líquido, comparação com XMRig. Produção só com estabilidade, segurança e lucro comprovados.

## 18. Preservação
- Não apagar: código original, `miner_jni.cpp`, `CMakeLists.txt`, RandomX, NDKs, SDK, a `.so` compilada, backups do Gradle, configurações sem backup.
- Não substituir o XMRig pelo benchmark JNI.
- Não afirmar mineração em pool, shares ou lucro sem evidência.
- Sem mineração de produção no G54.

## 19. Status oficial
Código nativo ARM64: **COMPILADO** · JNI: **INTEGRADA** · AAPT2 ARM64: **TESTADO COM API 35** · APK: **PENDENTE** · Teste no aparelho: **PENDENTE** · Mineração em pool: **NÃO COMPROVADA** · Lucro: **NÃO COMPROVADO**.

---

## 20. Notas e recomendações do Claude (11/12/2026)
1. **`/tmp` não é lugar para o aapt2.** O `/tmp` do Termux/PRoot é apagado ao reiniciar, e o Gradle global apontaria para um arquivo que some. Antes do passo 14: `mkdir -p ~/.local/bin && cp /tmp/aapt2-test/aapt2 ~/.local/bin/aapt2-revanced-1.1.0 && chmod +x ~/.local/bin/aapt2-revanced-1.1.0 && sha256sum ~/.local/bin/aapt2-revanced-1.1.0`. Usar esse caminho absoluto (com `/data/data/com.termux/files/home/...`) no global e no projeto.
2. **Alternativa gratuita que evita o celular: GitHub Actions.** O próprio pacote se chama "CLOUD-ARM64-CI" e provavelmente já traz um workflow. Num repositório privado, o runner Ubuntu x86_64 tem SDK e AAPT2 oficiais e compila o APK, inclusive a `.so` via `externalNativeBuild`, sem hack de AAPT2, sem aquecer o telefone e sem gastar bateria. O APK sai como artifact para baixar no celular. Cabe na franquia grátis (2.000 min/mês em privado). Pode ser delegado ao Copilot. Ainda não verifiquei se o workflow existe no ZIP.
3. **O VPS não é ambiente de build nem de mineração.** É 1 vCPU AMD EPYC 7552 (AES e AVX2 sim), 3,3 GiB de RAM (≈1,7 GiB livres com CMS e n8n) e 46 hugepages de 2 MB. O RandomX Fast (~2,08 GiB) não cabe com folga, e o Gradle disputaria memória com o CMS. Os termos do provedor do VPS sobre mineração não foram verificados.
4. **Termos de uso:** Render e Cloudflare proíbem mineração de criptomoedas na infraestrutura deles. Não rodar minerador nem pool no orlos-1, nos Workers ou no R2. O minerador web com consentimento roda no navegador do visitante, não no servidor. Mesmo assim, conferir os termos antes de publicar `/miner` no alexevs.lat.
5. **A pool própria (Handoff Mestre §3) precisa de servidor próprio**, com monerod e wallet RPC. Não existe opção grátis adequada hoje. Fica para quando houver equipamento.
6. O `/miner` responde 404 no alexevs.lat e no VPS: o minerador web 2.2.1 não está publicado.

## 21. Plano B — compilar no VPS se o GitHub Actions falhar (preparado em 11/12, NÃO executado)
- Script: `/root/alexevs/quantumminer/build-vps.sh` (`--checar` padrão · `--instalar` · `--compilar`). Trabalha numa cópia, confere o sha256 do ZIP e da .so, remove o override do aapt2 só na cópia.
- Gera: APK debug arm64-v8a (com a .so do celular, sha256 conferido) + `.so` x86_64 compilada do fonte + APK debug x86_64 (cópia com abiFilters trocado; serve para emulador/PC x86_64).
- Proteção do VPS: teto de 2,3 GB de RAM (systemd-run), prioridade baixa, 1 worker, swap temporária de 2 GiB removida ao fim. CMS e n8n continuam rodando.
- Fonte: o ZIP enviado do celular por `scp` para `/root/alexevs/quantumminer/` ou o repositório privado com token em `/root/.github_token`.
- Estado da checagem em 11/12: faltam JDK, CMake, Ninja, SDK, NDK e Gradle (o `--instalar` resolve) e falta a fonte.

## 12/12/2026 — pool real e versões publicadas (testado)
- qminer-gui 2.3.2 PUBLICADO (Win/Linux/ARM64, downloads conferidos). Pool padrão: gulf.moneroocean.stream:10001.
- Teste real 15 min no VPS (1 thread, 38 H/s): MoneroOcean = 5 shares aceitas, 0 rejeitadas, 0 quedas.
  SupportXMR = 0 shares, a pool fecha a conexão a cada ~5 min sem shares (nem keepalived nem getjob evitam).
- Dificuldade inicial sondada (login sem minerar): SupportXMR 3333 = 75000 (5555 = 150k, 7777 = 300k; "+N" ignorado);
  MoneroOcean 10001 = 10000 (mínimo, "+N" abaixo disso ignorado); HashVault 80 = 72000, com "+N" = 20000; xmrpool.eu 3333 = 45000.
- 2.3.2: keepalive agora é getjob a cada 60 s; reconecta em 1 s quando a pool fecha após ≥ 60 s conectado.
- qminer CLI 2.3.0 ARM64 PUBLICADO: --autotune (Welch) escolheu "1 thread + páginas grandes": 33,7 vs 24,9 H/s (t = 7,76, significativo).
- Páginas grandes do VPS devolvidas para 46.
