// AlexeVS QuantumMiner CLI — versão desktop (Linux x86_64/ARM64 e Windows x86_64).
// Usa a RandomX oficial (tevador/RandomX v2.0.1), a mesma do app Android.
//
// O QUE ESTE PROGRAMA FAZ: autoteste com os vetores oficiais da RandomX e benchmark
// controlado (modo light por padrão). NÃO conecta em pool, NÃO usa rede e NÃO minera.
// A mineração em pool (Stratum) ainda não existe — ver HANDOFF-QUANTUMMINER.md.
//
// Segurança: tempo máximo, limite de threads, modo fast (≈2,1 GiB) só com --allow-fast
// e só se houver memória livre; Ctrl+C para na hora.

#include "randomx.h"
#include "qminer_affinity.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif

static const char* VERSAO = "AlexeVS QuantumMiner CLI 2.3.0-desktop (RandomX v2.0.1)";
static std::atomic<bool> g_parar{false};
static bool g_quieto = false;   // autotune: suprime a saída do benchmark
static double g_hs = 0;         // última taxa medida (H/s)
#define info(...) do { if (!g_quieto) printf(__VA_ARGS__); } while (0)
static void ao_sinal(int) { g_parar = true; }

static uint64_t memoria_livre() {
#ifdef _WIN32
  MEMORYSTATUSEX m; m.dwLength = sizeof(m);
  return GlobalMemoryStatusEx(&m) ? (uint64_t)m.ullAvailPhys : 0;
#else
  // MemAvailable (inclui cache que o kernel libera); se não existir, usa páginas livres
  if (FILE* f = fopen("/proc/meminfo", "r")) {
    char linha[256]; unsigned long long kb = 0;
    while (fgets(linha, sizeof linha, f)) if (sscanf(linha, "MemAvailable: %llu kB", &kb) == 1) break;
    fclose(f);
    if (kb) return kb * 1024ull;
  }
  long p = sysconf(_SC_AVPHYS_PAGES), s = sysconf(_SC_PAGESIZE);
  return (p > 0 && s > 0) ? (uint64_t)p * (uint64_t)s : 0;
#endif
}

static std::string hex(const uint8_t* b, size_t n) {
  static const char* d = "0123456789abcdef"; std::string s;
  for (size_t i = 0; i < n; i++) { s += d[b[i] >> 4]; s += d[b[i] & 15]; }
  return s;
}

struct Cache { randomx_cache* c = nullptr; ~Cache() { if (c) randomx_release_cache(c); } };
struct Dataset { randomx_dataset* d = nullptr; ~Dataset() { if (d) randomx_release_dataset(d); } };
struct VM { randomx_vm* v = nullptr; ~VM() { if (v) randomx_destroy_vm(v); } };

// Cria cache; se páginas grandes/JIT falharem, tenta de novo com flags mais simples.
static bool criar_cache(Cache& c, randomx_flags& f, const char* key, size_t klen) {
  for (randomx_flags tent : { f, (randomx_flags)(f & ~RANDOMX_FLAG_LARGE_PAGES), (randomx_flags)(f & ~(RANDOMX_FLAG_LARGE_PAGES | RANDOMX_FLAG_JIT)) }) {
    c.c = randomx_alloc_cache(tent);
    if (c.c) { f = tent; randomx_init_cache(c.c, key, klen); return true; }
  }
  return false;
}

// ---------- Autoteste com os vetores oficiais (src/tests/tests.cpp da RandomX v2.0.1) ----------
static int autoteste() {
  struct Vetor { const char* nome; bool v2; const char* key; const char* in; const char* esperado; };
  const Vetor vs[] = {
    { "RandomX v1 (Monero atual)", false, "test key 000", "This is a test", "639183aae1bf4c9a35884cb46b09cad9175f04efd7684e7262a0ac1c2f0b4e3f" },
    { "RandomX v2",                true,  "test key 000", "This is a test", "22ec6b861b3eb23686b2efbad69513c967ecfce80983df66c9c5b4fbfb4cdb6f" },
  };
  int falhas = 0;
  for (bool usar_jit : { false, true }) {
    for (const auto& v : vs) {
      randomx_flags f = randomx_get_flags();
      f = (randomx_flags)(f & ~RANDOMX_FLAG_LARGE_PAGES);
      if (!usar_jit) f = (randomx_flags)(f & ~RANDOMX_FLAG_JIT);
      if (v.v2) f = (randomx_flags)(f | RANDOMX_FLAG_V2); else f = (randomx_flags)(f & ~RANDOMX_FLAG_V2);
      if (usar_jit && !(f & RANDOMX_FLAG_JIT)) continue;  // CPU sem JIT
      Cache c; VM vm;
      if (!criar_cache(c, f, v.key, strlen(v.key)) || !(vm.v = randomx_create_vm(f, c.c, nullptr))) {
        printf("  FALHA  %-26s %-12s (não alocou)\n", v.nome, usar_jit ? "JIT" : "interpretado"); falhas++; continue;
      }
      uint8_t h[RANDOMX_HASH_SIZE];
      randomx_calculate_hash(vm.v, v.in, strlen(v.in), h);
      bool ok = hex(h, sizeof h) == v.esperado;
      printf("  %-6s %-26s %-12s %s\n", ok ? "OK" : "FALHA", v.nome, usar_jit ? "JIT" : "interpretado", hex(h, sizeof h).c_str());
      if (!ok) falhas++;
    }
  }
  printf(falhas ? "AUTOTESTE: FALHOU (%d)\n" : "AUTOTESTE: OK — hashes iguais aos vetores oficiais\n", falhas);
  return falhas ? 1 : 0;
}

// ---------- Benchmark controlado ----------
// ---------- Controle térmico (histerese) ----------
// Lê a maior temperatura em /sys/class/thermal (Linux/Android/Termux) em °C; -1 se não houver.
// QMINER_THERMAL_FILE permite apontar para outro arquivo (testes).
static double temperatura_max() {
#ifdef _WIN32
  return -1;
#else
  double maior = -1;
  auto ler = [&](const std::string& c) {
    FILE* fp = fopen(c.c_str(), "r"); if (!fp) return;
    long v; if (fscanf(fp, "%ld", &v) == 1) { double t = v > 1000 ? v / 1000.0 : (double)v; if (t > maior && t < 150) maior = t; }
    fclose(fp);
  };
  if (const char* e = getenv("QMINER_THERMAL_FILE")) { ler(e); return maior; }
  for (int i = 0; i < 64; i++) ler("/sys/class/thermal/thermal_zone" + std::to_string(i) + "/temp");
  return maior;
#endif
}

static int benchmark(uint64_t hashes, unsigned threads, unsigned segundos, bool fast, bool v2, bool sem_jit,
                     bool huge, double max_temp, unsigned duty, const std::vector<unsigned>& pin = {}) {
  randomx_flags f = randomx_get_flags();
  if (huge) f = (randomx_flags)(f | RANDOMX_FLAG_LARGE_PAGES);
  if (sem_jit) f = (randomx_flags)(f & ~RANDOMX_FLAG_JIT);
  if (v2) f = (randomx_flags)(f | RANDOMX_FLAG_V2);
  if (fast) f = (randomx_flags)(f | RANDOMX_FLAG_FULL_MEM | RANDOMX_FLAG_LARGE_PAGES);

  const uint64_t precisa = fast ? (2400ull << 20) : (256ull << 20) + threads * (2ull << 20);
  const uint64_t livre = memoria_livre();
  info("memória livre: %llu MiB | necessária (aprox.): %llu MiB\n", (unsigned long long)(livre >> 20), (unsigned long long)(precisa >> 20));
  if (livre && livre < precisa + (256ull << 20)) {
    fprintf(stderr, "ERRO: memória livre insuficiente (com margem de 256 MiB). Abortado.\n"); return 3;
  }

  const char key[] = "AlexeVS QuantumMiner benchmark key";
  Cache c; Dataset ds;
  randomx_flags fc = (randomx_flags)(f & ~RANDOMX_FLAG_FULL_MEM);
  if (!criar_cache(c, fc, key, sizeof key - 1)) { fprintf(stderr, "ERRO: não alocou o cache RandomX\n"); return 4; }
  const bool cache_grande = fc & RANDOMX_FLAG_LARGE_PAGES;
  f = (randomx_flags)((f & ~RANDOMX_FLAG_JIT) | (fc & RANDOMX_FLAG_JIT));

  if (fast) {
    ds.d = randomx_alloc_dataset(f);
    if (!ds.d) { f = (randomx_flags)(f & ~RANDOMX_FLAG_LARGE_PAGES); ds.d = randomx_alloc_dataset(f); }
    if (!ds.d) { fprintf(stderr, "ERRO: não alocou o dataset (≈2 GiB)\n"); return 4; }
    const unsigned long total = randomx_dataset_item_count();
    info("inicializando dataset (%lu itens) com %u thread(s)...\n", total, threads);
    std::vector<std::thread> ts;
    for (unsigned i = 0; i < threads; i++) {
      // divisão exata: cada thread pega [ini, fim) — sem sobreposição e sem itens perdidos
      unsigned long ini = (unsigned long)((uint64_t)total * i / threads), fim = (unsigned long)((uint64_t)total * (i + 1) / threads);
      ts.emplace_back([&, ini, fim, i] { if (!pin.empty()) qminer::pin_atual(qminer::pin_cpu(pin, i)); randomx_init_dataset(ds.d, c.c, ini, fim - ini); });
    }
    for (auto& t : ts) t.join();
  }

  std::vector<std::unique_ptr<VM>> vms;
  for (unsigned i = 0; i < threads; i++) {
    auto vm = std::make_unique<VM>();
    vm->v = randomx_create_vm(f, fast ? nullptr : c.c, fast ? ds.d : nullptr);
    if (!vm->v && (f & RANDOMX_FLAG_LARGE_PAGES)) { f = (randomx_flags)(f & ~RANDOMX_FLAG_LARGE_PAGES); vm->v = randomx_create_vm(f, fast ? nullptr : c.c, fast ? ds.d : nullptr); }
    if (!vm->v) { fprintf(stderr, "ERRO: não criou a VM %u\n", i); return 4; }
    vms.push_back(std::move(vm));
  }

  info("modo: %s | algoritmo: %s | JIT: %s | AES por hardware: %s | páginas grandes: %s | threads: %u\n",
         fast ? "fast" : "light", v2 ? "RandomX v2" : "RandomX v1", (f & RANDOMX_FLAG_JIT) ? "sim" : "não",
         (f & RANDOMX_FLAG_HARD_AES) ? "sim" : "não", (f & RANDOMX_FLAG_LARGE_PAGES) || cache_grande ? "sim" : "não", threads);
  if (huge) info("páginas grandes: cache %s | área de trabalho das threads %s\n", cache_grande ? "sim" : "não (sem páginas livres)", (f & RANDOMX_FLAG_LARGE_PAGES) ? "sim" : "não (sem páginas livres)");
  if (duty < 100) info("limite de energia: %u%% do tempo (ciclos de 100 ms)\n", duty);
  if (!pin.empty()) { info("pinning: thread i no núcleo"); for (unsigned c : pin) info(" %u", c); info(" (cicla se faltar)\n"); }
  double t_ini = -1;
  if (max_temp > 0) {
    t_ini = temperatura_max();
    if (t_ini < 0) { fprintf(stderr, "ERRO: --max-temp pedido, mas não há sensor de temperatura legível neste sistema.\n"); return 5; }
    info("controle térmico: pausa em %.1f °C, volta em %.1f °C (agora: %.1f °C)\n", max_temp, max_temp - 2, t_ini);
  }
  std::atomic<bool> pausado{false};
  std::atomic<unsigned> pausas{0};
  std::atomic<bool> fim_termico{false};
  std::atomic<double> t_max_vista{t_ini};
  double seg_pausado = 0;

  std::atomic<uint64_t> feitos{0};
  std::atomic<uint8_t> ultimo[RANDOMX_HASH_SIZE] = {};
  const auto t0 = std::chrono::steady_clock::now();
  const auto limite = t0 + std::chrono::seconds(segundos);
  std::vector<std::thread> ts;
  for (unsigned i = 0; i < threads; i++) {
    ts.emplace_back([&, i] {
      if (!pin.empty() && !qminer::pin_atual(qminer::pin_cpu(pin, i)))
        fprintf(stderr, "AVISO: thread %u não fixou no núcleo %u (segue sem pinning)\n", i, qminer::pin_cpu(pin, i));
      uint8_t in[76] = {0}, h[RANDOMX_HASH_SIZE];
      uint32_t nonce = i;
      auto janela = std::chrono::steady_clock::now();
      unsigned desde_relogio = 0;
      while (!g_parar && (++desde_relogio < 16 || (desde_relogio = 0, std::chrono::steady_clock::now() < limite))) {
        if (pausado) { std::this_thread::sleep_for(std::chrono::milliseconds(200)); janela = std::chrono::steady_clock::now(); continue; }
        if (duty < 100) {  // trabalha duty ms a cada 100 ms; descansa o resto
          auto agora = std::chrono::steady_clock::now();
          if (agora - janela >= std::chrono::milliseconds(duty)) {
            std::this_thread::sleep_until(janela + std::chrono::milliseconds(100));
            janela = std::chrono::steady_clock::now();
          }
        }
        if (feitos.fetch_add(1) >= hashes) break;
        memcpy(in + 39, &nonce, 4); nonce += threads;
        randomx_calculate_hash(vms[i]->v, in, sizeof in, h);
        if (i == 0) for (int k = 0; k < RANDOMX_HASH_SIZE; k++) ultimo[k] = h[k];
      }
    });
  }
  if (max_temp > 0) {  // vigia: lê a temperatura a cada 1 s, histerese de 2 °C
    std::thread vigia([&] {
      auto pausa_ini = std::chrono::steady_clock::now();
      while (!fim_termico) {
        double t = temperatura_max();
        if (t > t_max_vista) t_max_vista = t;
        if (!pausado && t >= max_temp) { pausado = true; pausas++; pausa_ini = std::chrono::steady_clock::now(); }
        else if (pausado && t <= max_temp - 2) { pausado = false; seg_pausado += std::chrono::duration<double>(std::chrono::steady_clock::now() - pausa_ini).count(); }
        for (int k = 0; k < 10 && !fim_termico; k++) std::this_thread::sleep_for(std::chrono::milliseconds(100));
      }
      if (pausado) seg_pausado += std::chrono::duration<double>(std::chrono::steady_clock::now() - pausa_ini).count();
    });
    for (auto& t : ts) t.join();
    fim_termico = true; vigia.join();
  } else {
    for (auto& t : ts) t.join();
  }
  const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
  uint64_t n = std::min<uint64_t>(feitos.load(), hashes);
  uint8_t h[RANDOMX_HASH_SIZE]; for (int k = 0; k < RANDOMX_HASH_SIZE; k++) h[k] = ultimo[k];
  g_hs = s > 0 ? n / s : 0.0;
  info("RESULTADO: %llu hashes em %.2f s = %.2f H/s%s | último hash: %s...\n", (unsigned long long)n, s, s > 0 ? n / s : 0.0,
         g_parar ? " (interrompido)" : "", hex(h, 8).c_str());
  if (max_temp > 0) info("TÉRMICO: %u pausa(s), %.1f s pausado, máxima vista %.1f °C\n", pausas.load(), seg_pausado, t_max_vista.load());
  return 0;
}

// ---------- Autotune com inferência estatística ----------
// Potência da bateria (W) se o aparelho estiver descarregando; -1 se indisponível.
static double potencia_bateria() {
#ifdef _WIN32
  return -1;
#else
  for (const char* b : {"battery", "BAT0", "BAT1"}) {
    std::string d = std::string("/sys/class/power_supply/") + b + "/";
    auto ler = [&](const char* n, double& v) { FILE* f = fopen((d + n).c_str(), "r"); if (!f) return false; bool ok = fscanf(f, "%lf", &v) == 1; fclose(f); return ok; };
    char st[32] = {0}; FILE* f = fopen((d + "status").c_str(), "r"); if (!f) continue; if (fscanf(f, "%31s", st) != 1) st[0] = 0; fclose(f);
    if (strcmp(st, "Discharging") != 0) continue;
    double p, i, v;
    if (ler("power_now", p) && p > 0) return p / 1e6;
    if (ler("current_now", i) && ler("voltage_now", v) && i != 0 && v > 0) return std::fabs(i) / 1e6 * v / 1e6;
  }
  return -1;
#endif
}

// t crítico bicaudal 95% (Student) por graus de liberdade
static double t95(double df) {
  static const double t[] = {0, 12.706, 4.303, 3.182, 2.776, 2.571, 2.447, 2.365, 2.306, 2.262, 2.228, 2.201, 2.179, 2.160, 2.145, 2.131, 2.120, 2.110, 2.101, 2.093, 2.086};
  int k = (int)std::floor(df); if (k < 1) k = 1; return k <= 20 ? t[k] : (k <= 30 ? 2.042 : 1.960);
}

struct Candidato { unsigned thr; bool huge; std::vector<double> hs, w; };
static double media(const std::vector<double>& v) { double s = 0; for (double x : v) s += x; return v.empty() ? 0 : s / v.size(); }
static double var(const std::vector<double>& v) { if (v.size() < 2) return 0; double m = media(v), s = 0; for (double x : v) s += (x - m) * (x - m); return s / (v.size() - 1); }

static int autotune(unsigned max_thr, unsigned seg, unsigned rodadas, bool v2, double max_temp, unsigned duty, const std::vector<unsigned>& pin = {}) {
  std::vector<Candidato> cs;
  for (unsigned t = 1; t <= max_thr; t++) for (bool h : {false, true}) cs.push_back({t, h, {}, {}});
  printf("autotune: %zu candidatos x %u rodadas x %u s (ordem intercalada, para o ruído atingir todos igual)\n", cs.size(), rodadas, seg);
  g_quieto = true;
  for (unsigned r = 1; r <= rodadas && !g_parar; r++) {
    for (size_t k = 0; k < cs.size() && !g_parar; k++) {
      Candidato& c = cs[(k + r) % cs.size()];  // gira a ordem a cada rodada
      std::atomic<bool> fim{false}; double soma_w = 0; int n_w = 0;
      std::thread medidor([&] { while (!fim) { double w = potencia_bateria(); if (w > 0) { soma_w += w; n_w++; } for (int i = 0; i < 10 && !fim; i++) std::this_thread::sleep_for(std::chrono::milliseconds(100)); } });
      g_hs = 0;
      int rc = benchmark(10000000, c.thr, seg, false, v2, false, c.huge, max_temp, duty, pin);
      fim = true; medidor.join();
      if (rc != 0) { g_quieto = false; fprintf(stderr, "ERRO: o candidato %u thread(s) falhou (código %d)\n", c.thr, rc); return rc; }
      c.hs.push_back(g_hs); if (n_w) c.w.push_back(soma_w / n_w);
      printf("  rodada %u | %u thread(s) %-17s %7.2f H/s%s\n", r, c.thr, c.huge ? "+ páginas grandes" : "", g_hs,
             n_w ? (" | " + std::to_string(soma_w / n_w).substr(0, 5) + " W").c_str() : "");
      fflush(stdout);
    }
  }
  g_quieto = false;
  // ranking por média; IC 95% de cada um; Welch entre o 1º e o 2º
  std::vector<size_t> ord(cs.size()); for (size_t i = 0; i < ord.size(); i++) ord[i] = i;
  std::sort(ord.begin(), ord.end(), [&](size_t a, size_t b) { return media(cs[a].hs) > media(cs[b].hs); });
  printf("\nRANKING (média ± IC 95%%):\n");
  for (size_t i : ord) {
    const auto& c = cs[i]; double n = c.hs.size(), m = media(c.hs), ic = n > 1 ? t95(n - 1) * std::sqrt(var(c.hs) / n) : 0;
    std::string ef = c.w.size() == c.hs.size() && !c.w.empty() ? " | " + std::to_string(m / media(c.w)).substr(0, 6) + " H/J" : "";
    printf("  %u thread(s) %-17s %7.2f ± %.2f H/s%s\n", c.thr, c.huge ? "+ páginas grandes" : "", m, ic, ef.c_str());
  }
  if (cs.size() >= 2 && rodadas >= 2) {
    const auto &a = cs[ord[0]], &b = cs[ord[1]];
    double va = var(a.hs) / a.hs.size(), vb = var(b.hs) / b.hs.size(), d = media(a.hs) - media(b.hs);
    double se = std::sqrt(va + vb), df = (va + vb) * (va + vb) / ((va * va) / (a.hs.size() - 1) + (vb * vb) / (b.hs.size() - 1) + 1e-300);
    double tt = se > 0 ? d / se : 1e9;
    bool sig = tt > t95(df);
    printf("\nVENCEDOR: %u thread(s)%s — %s (Welch t = %.2f, crítico 95%% = %.2f, df = %.1f)\n", a.thr, a.huge ? " + páginas grandes" : "",
           sig ? "diferença para o 2º é SIGNIFICATIVA" : "EMPATE estatístico com o 2º: escolha o mais econômico ou meça mais rodadas",
           tt, t95(df), df);
    printf("comando: qminer --bench --threads %u%s\n", a.thr, a.huge ? " --huge-pages" : "");
  } else {
    printf("\n(meça ao menos 2 rodadas para ter inferência estatística)\n");
  }
  return 0;
}

static void ajuda() {
  printf("%s\n\n"
         "Uso:\n"
         "  qminer --selftest                 confere a RandomX com os vetores oficiais (v1 e v2)\n"
         "  qminer --bench [opções]           benchmark controlado (padrão: light, 1 thread, 200 hashes, até 60 s)\n"
         "  qminer --autotune [opções]        acha a melhor configuração deste aparelho com teste estatístico\n"
         "      --max-threads N (padrão: todos) --seconds N por medição (padrão 20) --rounds N (padrão 3)\n\n"
         "Opções do benchmark:\n"
         "  --hashes N        quantidade de hashes (1..10000000, padrão 200)\n"
         "  --threads N       threads (1..%u, padrão 1)\n"
         "  --seconds N       tempo máximo (1..3600, padrão 60)\n"
         "  --v2              usa o algoritmo RandomX v2 (o Monero usa v1)\n"
         "  --no-jit          desliga o JIT (modo interpretado, para comparação)\n"
         "  --huge-pages      usa páginas grandes (menos falhas de TLB); recua sozinho se não houver\n"
         "  --max-temp C      pausa em C °C e volta em C-2 °C (30..95; Linux/Android)\n"
         "  --duty P          economia de energia: trabalha P%% do tempo (10..100, padrão 100)\n"
         "  --fast            modo fast (dataset ≈2,1 GiB) — exige também --allow-fast\n"
         "  --allow-fast      confirma que este computador aguenta o modo fast\n"
         "  --pin LISTA       fixa a thread i no núcleo LISTA[i] (ex.: --pin 6,7,0,1,2,3 no Moto G54:\n"
         "                    A78 primeiro, depois A55; sem --pin, o SO escolhe e migra as threads)\n\n"
         "Este programa não usa rede, não conecta em pool e não minera.\n", VERSAO, std::max(1u, std::thread::hardware_concurrency()));
}

int main(int argc, char** argv) {
  std::signal(SIGINT, ao_sinal);
  std::signal(SIGTERM, ao_sinal);
  if (argc < 2) { ajuda(); return 0; }
  std::string modo = argv[1];
  if (modo == "--version") { printf("%s\n", VERSAO); return 0; }
  if (modo == "--help" || modo == "-h") { ajuda(); return 0; }
  printf("%s\n", VERSAO);
  if (modo == "--selftest") return autoteste();
  const bool tune = modo == "--autotune";
  if (modo != "--bench" && !tune) { ajuda(); return 2; }

  uint64_t hashes = 200; unsigned threads = 1, segundos = 60; bool fast = false, allow = false, v2 = false, sem_jit = false, huge = false;
  double max_temp = 0; unsigned duty = 100; unsigned rodadas = 3, max_thr_tune = 0; bool seg_dado = false;
  std::vector<unsigned> pin;
  const unsigned maxthr = std::max(1u, std::thread::hardware_concurrency());
  for (int i = 2; i < argc; i++) {
    std::string a = argv[i];
    auto num = [&](uint64_t lo, uint64_t hi) -> uint64_t {
      if (i + 1 >= argc) { fprintf(stderr, "ERRO: falta valor para %s\n", a.c_str()); exit(2); }
      char* fim = nullptr; unsigned long long v = strtoull(argv[++i], &fim, 10);
      if (!fim || *fim || v < lo || v > hi) { fprintf(stderr, "ERRO: %s deve estar entre %llu e %llu\n", a.c_str(), (unsigned long long)lo, (unsigned long long)hi); exit(2); }
      return v;
    };
    if (a == "--hashes") hashes = num(1, 10000000);
    else if (a == "--threads") threads = (unsigned)num(1, maxthr);
    else if (a == "--seconds") { segundos = (unsigned)num(1, 3600); seg_dado = true; }
    else if (tune && a == "--rounds") rodadas = (unsigned)num(1, 20);
    else if (tune && a == "--max-threads") max_thr_tune = (unsigned)num(1, maxthr);
    else if (a == "--fast") fast = true;
    else if (a == "--allow-fast") allow = true;
    else if (a == "--v2") v2 = true;
    else if (a == "--no-jit") sem_jit = true;
    else if (a == "--huge-pages") huge = true;
    else if (a == "--max-temp") max_temp = (double)num(30, 95);
    else if (a == "--duty") duty = (unsigned)num(10, 100);
    else if (a == "--pin") { if (i + 1 >= argc || !qminer::parse_pin(argv[++i], pin) || pin.empty()) { fprintf(stderr, "ERRO: --pin espera lista de núcleos, ex.: --pin 6,7,0,1,2,3\n"); return 2; } }
    else { fprintf(stderr, "ERRO: opção desconhecida %s\n", a.c_str()); return 2; }
  }
  if (fast && !allow) { fprintf(stderr, "ERRO: --fast usa ≈2,1 GiB de RAM; confirme com --allow-fast.\n"); return 2; }
  if (tune) {
    if (fast) { fprintf(stderr, "ERRO: o autotune só usa o modo light (seguro para celular).\n"); return 2; }
    return autotune(max_thr_tune ? max_thr_tune : maxthr, seg_dado ? segundos : 20, rodadas, v2, max_temp, duty, pin);
  }
  return benchmark(hashes, threads, segundos, fast, v2, sem_jit, huge, max_temp, duty, pin);
}
