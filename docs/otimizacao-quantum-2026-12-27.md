# QuantumMiner RX/0 + MinotaurX — otimização com prova (2026-12-27)

Escopo: mudanças propostas em branch/PR para o repo
`testestestesteste4040-collab/alexevs-quantumminer` (pesquisa power2b + otimização + rodada de teste).
Regra: default = comportamento atual; tudo que é risco/ganho não medido ficou atrás de toggle.

## Estrutura encontrada (repo)

- `desktop/src/qminer_cli.cpp` — CLI benchmark/autoteste RandomX (light e fast, `--huge-pages`, autotune Welch). Não minera.
- `desktop/src/qminer_gui.cpp` — minerador Stratum rx/0 próprio + interface web local; MinotaurX via processo externo cpuminer-opt (GPLv2, sem código dele no repo). Também é a lib do APK (`QMINER_LIB`, via `android/app/src/main/cpp/jni_bridge.cpp`).
- `desktop/third_party/RandomX` — RandomX tevador/Monero, BSD-3 (LICENSE no repo). `desktop/third_party/nlohmann` — MIT.
- `android/` — APK 2.5.0 (WebView + `libalexevs_qminer.so` + `libcpuminer.so` compilado por `android/build-cpuminer-android.sh`, cpuminer-opt v26.1 GPLv2, m7m removido, curl estática sem SSL).
- `wizard/qminer-wizard.sh` — configuração/instalação; threads padrão = nproc/2 (Termux: 1).
- Licenças conferidas em `CREDITOS.md`: nenhum código GPL foi copiado; MinotaurX continua processo externo. As mudanças abaixo são código próprio ou flags/argumentos.

## Achados que motivaram as mudanças

1. **O GUI RX/0 só minerava em modo light** (cache 256 MiB, `randomx_create_vm(f, cache, nullptr)`, sem `RANDOMX_FLAG_FULL_MEM`/dataset). O CLI já tinha fast. Medição do próprio repo (`BENCH-ALGORITMOS.md`, container 4 vCPU): light 139 H/s x fast ~1.836 H/s (rajada) em 4 threads — ou seja, em desktop com RAM, o GUI estava deixando a maior parte do hashrate na mesa. No celular, fast continua proibido por padrão (regra do handoff).
2. **Build desktop sem otimização no código próprio**: `desktop/CMakeLists.txt` não definia `CMAKE_BUILD_TYPE`; só a RandomX forçava Release no diretório dela. Resultado medido abaixo: `qminer_cli.cpp` compilava sem `-O` (=-O0), RandomX com `-O3 -maes`.
3. **Sem pinning em lugar nenhum** (nem RX/0, nem cpuminer-opt): o SO migra threads entre A78/A55, jogando fora cache/scratchpad quente. Lição power2b no mesmo aparelho: 6 threads pinadas > 8, e reduzir tráfego/migração ganha.
4. **Android**: `cppFlags '-O2'`; código GUI/JNI compilava genérico (sem `-march`), enquanto a RandomX usa `armv8-a+crypto`. cpuminer-opt Android compilado com `-O2` (desktop usa `-O3 -march=haswell`, segundo `CREDITOS.md`).
5. **Hot path GUI**: lock de `job_mx_` a cada hash (além do `shared_lock` do cache, que é necessário p/ troca de seed). Custo pequeno frente ao hash, mas removível sem risco com espelho atômico da geração.
6. **cpuminer-opt filho com nice 10 fixo** (prioridade baixa): bom p/ UI, ruim se algo disputar CPU. Virou toggle.
7. RandomX já faz o certo por padrão: JIT + AES por hardware (`randomx_get_flags`), `-maes` x86 / `-march=armv8-a+crypto` ARM64, huge pages com fallback no desktop. No Android, JIT/AES ficam desligados por padrão por crash conhecido (SEGV_ACCERR) e ligam com arquivos `~/jit`/`~/aes` — mantido; é item de A/B na rodada, 1 variável por vez.

## O que mudou (arquivos)

| Arquivo | Mudança | Default |
|---|---|---|
| `desktop/src/qminer_affinity.hpp` (novo) | parse de lista de núcleos, pin da thread atual (Linux `sched_setaffinity`, Android via syscall, Windows `SetThreadAffinityMask`), máscara hex p/ cpuminer-opt | — |
| `desktop/src/qminer_cli.cpp` | `--pin 6,7,0,1,2,3` (bench, autotune e init do dataset); relógio do limite a cada 16 hashes | sem pin = igual |
| `desktop/src/qminer_gui.cpp` | config `pin` + `modo` (`light`/`fast`); fast com dataset multithread pinado, checagem de RAM (≥2.700 MiB livres), bloqueio no Android sem `QMINER_FAST_OK=1`, fallback p/ light com log; pin nas workers; job sem lock por hash; MinotaurX: `--cpu-affinity <máscara>` se houver pin, `QMINER_NICE` (padrão 10); campos pin/modo na página; `QMINER_PIN` vence a config (A/B) | `pin=""`, `modo="light"` = igual |
| `desktop/CMakeLists.txt` | `CMAKE_BUILD_TYPE=Release` por padrão; `QMINER_ARCH=default\|native` (native = `-march=native` na RandomX e no app); `QMINER_LTO` opt-in | portátil, sem LTO |
| `android/app/src/main/cpp/CMakeLists.txt` | `-march=armv8-a+crypto` p/ GUI/JNI (mesmo da RandomX; não sobe p/ v8.2 p/ não quebrar arm64 antigo) | — |
| `android/app/build.gradle` | `cppFlags '-O2'` → `'-O3'` | — |
| `android/build-cpuminer-android.sh` | `QMINER_CPU_CFLAGS` sobrescreve as CFLAGS p/ A/B; ecoa as flags usadas | idêntico (`-O2 -march=armv8-a+crypto+sha2+aes ...`) |
| `wizard/qminer-wizard.sh` | detecta heterogeneidade via `cpu_capacity` e sugere pin (maiores→menores); grava `pin` e `modo:"light"` no JSON | sem heterogeneidade = pin vazio |
| `scripts/rodada-quantum.sh` (novo) | roteiro de medição no G54 (abaixo) | — |
| `tests-local/test_affinity.cpp` (novo, não vai p/ repo) | teste do header de afinidade | — |

Originais fiéis p/ diff em `orig/` (mesmos caminhos relativos).

## Prova obtida nesta VM (x86_64, 4 vCPU Xeon compartilhada, gcc 13.3, cmake 3.28)

### 1. Flags de build — antes/depois (compile_commands.json)
Configure antes/depois em cópias locais (placeholders vazios só p/ fontes RandomX não baixadas, apenas p/ inspecionar flags; nada da RandomX foi compilado assim):

```
antes : qminer_cli.cpp  /usr/bin/c++ -I.../RandomX/src -std=gnu++17 ...            (sem -O = -O0)
antes : aes_hash.cpp    /usr/bin/c++ -maes -O3 -DNDEBUG -std=gnu++11 -fPIC ...     (RandomX já era -O3)
depois: qminer_cli.cpp  /usr/bin/c++ -I.../RandomX/src -O3 -DNDEBUG -std=gnu++17 ...
depois: aes_hash.cpp    /usr/bin/c++ -maes -O3 -DNDEBUG ...                        (inalterado)
-QMINER_ARCH=native: 32 comandos com -march=native (RandomX + app)
```
Conclusão honesta: o ganho de `-O3` é no código do app (loop Stratum/CLI), não no hash RandomX (já -O3/JIT). Não prometer H/s disso; é correção de build.

### 2. Pinning funciona (teste executado)
`tests-local/test_affinity.cpp` compilado e rodado: parse/máscara OK (`6,7,0,1,2,3` → máscara `0xcf`), `pin_atual(0)` + releitura `sched_getaffinity` = só cpu0. **TESTE: OK.**
Microbench sintético (varredura em buffer de 2 MiB/thread, 4 threads, AB/BA) foi **inconclusivo nesta VM compartilhada**: 1ª série +9,7/+42,6/+17,5/+15,9% pinado, 2ª série −6,3/−6,7/−8,3/−16,3%. Não é hashrate RandomX e não sustenta claim; quem decide é a rodada no G54.

### 3. Sintaxe/compilação do código alterado
- `qminer_cli.cpp`: `g++ -std=c++17 -O2 -Wall -Wextra -I <RandomX/src do repo> -fsyntax-only` → OK (header `randomx.h` real do repo).
- `qminer_gui.cpp`: idem → OK, mas com **stub local mínimo de nlohmann/json** (só p/ sintaxe; o json real não foi baixado — ver limite abaixo). As adições seguem os padrões já usados no arquivo (`j.value("pin", std::string())`, initializer de `cfg_json`). Objeto compilado referencia `randomx_release_dataset`/`randomx_vm_set_dataset`; `alloc/init_dataset` foram eliminados pelo otimizador por causa do stub (modo constante "light") — ou seja, o caminho fast **não foi exercitado**, só conferido por leitura/sintaxe.
- Ramo Android do header (syscall): syntax-check com `__ANDROID__` definido → OK.
- `wizard/qminer-wizard.sh`: `bash -n` OK + execução `--sim` com binário falso e HOME temporário → gravou JSON com `"pin": ""`, `"modo": "light"`, permissão 600.
- `android/build-cpuminer-android.sh`: `bash -n` OK (build real exige NDK, não rodado).
- `scripts/rodada-quantum.sh`: `sh -n` e `bash -n` OK; dry-run completo OK; execução curta real com binários falsos (SEG=1, PAUSA_SEG=0) → rc=0, log com timestamp e resumo.

### 4. Hashes/vetores
Não foi possível rodar o autoteste RandomX nesta VM (ver limite). Os vetores oficiais já estão no código (`qminer_cli.cpp`/`qminer_gui.cpp`: v1 `639183aa…0b4e3f`, v2 `22ec6b86…4cdb6f`, chave `test key 000`, entrada `This is a test`, fonte `src/tests/tests.cpp` da RandomX v2.0.1) e nenhuma mudança altera o cálculo do hash (só flags, afinidade, modo light/fast e sincronização). A rodada começa rodando `--selftest` nos dois binários; se falhar, parar.

## Limite honesto desta entrega (o que NÃO foi validado)

- **GitHub retornou HTTP 429** ao baixar as fontes em paralelo e, pela regra de parada, não fiz mais pedidos ao GitHub nesta tarefa. Baixei docs, código próprio completo (CLI/GUI/JNI/wizard/scripts/CMake) e parte da RandomX (56 arquivos em `_baixado-parcial/`); faltaram, entre outros, `blake2/*`, `vm_interpreted*`, `asm/*.inc` e todo o `nlohmann`. Por isso **não houve build completo nem benchmark RandomX/MinotaurX antes/depois nesta VM** — sem inventar número.
- VM com ~1,1 GiB livres no momento: modo fast (2,1 GiB) nem caberia p/ medir aqui.
- Sem sysroot ARM64 na VM (clang sem libc aarch64): compile-check ARM64 não rodado; código novo usa só POSIX/syscall e padrões já presentes.
- `--cpu-affinity`/`--benchmark` do cpuminer-opt: não conferidos no binário real (sem fonte/binário aqui). Por isso só entram com pin explícito, e a rodada confere o `--help` antes de usar.
- Ganho ARM (pin, -O3, armv8.2, nice, JIT/AES no Android): **nenhum prometido**. Tudo é hipótese p/ a rodada.

## Próxima rodada (Moto G54) — comandos exatos

Pré-condições: carregador, bateria >50%, temp. inicial ≤35 °C, tela desligada nos testes, apps fechados, sem capinha, superfície fria. Binários novos compilados (CLI/GUI com estas mudanças; cpuminer-opt atual serve p/ afinidade).

```sh
# na pasta com qminer, qminer-gui, cpuminer-opt (Termux)
bash rodada-quantum.sh                    # perfil curto: autoteste + RX/0 2/6 thr sem/com pin (AB/BA) + huge-pages, pausa 120s entre cada
PERFIL=completo bash rodada-quantum.sh    # 1/2/4/6/8 threads (longo: ~40 testes x (60s+120s))
QMINER_DRY=1 bash rodada-quantum.sh       # conferir comandos sem medir
```
O script: preflight (cpu_capacity, Features, bateria/temp via termux-api, wake-lock), autoteste, matriz RX/0 light `--bench --seconds 60 --hashes 10000000` com/sem `--pin 6,7,0,1,2,3` em ordem AB/BA, huge-pages A/B em 6 pinadas, MinotaurX `--benchmark` 2/6 thr com/sem `--cpu-affinity 0xcf` (se o `--help` confirmar as flags), pausa de 120 s entre **cada** teste, log `rodada-quantum-<timestamp>.log` com resumo `RESULTADO/Total`.

A/B manuais seguintes (1 variável por vez, pausa 120 s, anotar temp. inicial/final):
```sh
# GUI/APK Android: JIT e AES (arquivos vazios na HOME do app/Termux)
touch ~/jit;  # medir 6 thr pin 6,7,0,1,2,3 no GUI, 10 min, anotar H/s e temp.
touch ~/aes;  # repetir; se crashar (SEGV_ACCERR), remover os arquivos e registrar
# MinotaurX no GUI: nice e pin
QMINER_PIN=6,7,0,1,2,3 QMINER_NICE=10 ./qminer-gui --no-browser   # controle
QMINER_PIN=6,7,0,1,2,3 QMINER_NICE=0  ./qminer-gui --no-browser   # A/B
# cpuminer-opt Android: flags (build fora do aparelho/CI, depois medir igual)
QMINER_CPU_CFLAGS="-O3 -march=armv8-a+crypto+sha2+aes -flax-vector-conversions -fPIE -w" bash android/build-cpuminer-android.sh
QMINER_CPU_CFLAGS="-O3 -march=armv8.2-a+crypto -flax-vector-conversions -fPIE -w"        bash android/build-cpuminer-android.sh
# antes de qualquer -march com dotprod/fp16: conferir "Features" no /proc/cpuinfo do aparelho
# Desktop (não G54): modo fast do GUI + native
cmake -S desktop -B build -DQMINER_ARCH=native && cmake --build build -j
# config do GUI: "modo":"fast", "pin":"0,1,2,3", threads conforme núcleos; comparar com light no mesmo PC
```

## Pendências / riscos p/ o coordenador (branch/PR)

1. Build completo (desktop x86_64/ARM64, APK) e `--selftest` nos binários reais; benchmark antes/depois no mesmo hardware.
2. Testar caminho fast do GUI contra pool real/falsa (seed change, dataset init, shares) — código novo, só sintaxe conferida.
3. Confirmar `--cpu-affinity` no cpuminer-opt v26.1 empacotado; se não existir, remover o argumento (pin do MinotaurX fica só via máscara do processo pai, a implementar).
4. Decidir defaults só depois da rodada: pin sugerido no wizard já entra como padrão quando há big.LITTLE (usuário pode apagar); `modo` continua `light`.
5. `docs/pesquisa-power2b-moto-g54.md` já existia na pasta (outra tarefa) — não foi tocado.
