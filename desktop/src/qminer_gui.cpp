// AlexeVS QuantumMiner GUI — minerador RandomX (Monero, rx/0) com interface web local e leve.
// A interface abre no navegador em http://127.0.0.1:PORTA (só aceita conexões do próprio aparelho).
// Taxa de desenvolvimento de 0,5% aberta e visível (ver QMINER_DEV_WALLET_*), sem início automático: só minera quando o usuário aperta "Iniciar".
// Licença das dependências: RandomX (BSD-3), nlohmann/json (MIT).
#include "randomx.h"
#include "qminer_affinity.hpp"
#include <nlohmann/json.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <fstream>
#include <memory>
#include <mutex>
#include <random>
#include <shared_mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
typedef SOCKET sock_t;
#define FECHAR closesocket
#else
#include <arpa/inet.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <unistd.h>
typedef int sock_t;
#define INVALID_SOCKET (-1)
#define FECHAR close
#endif

using json = nlohmann::json;
using relogio = std::chrono::steady_clock;
static const char* VERSAO = "2.4.0";
static const char* AGENTE = "AlexeVS-QuantumMiner/2.4.0";
static std::atomic<bool> g_sair{false};

// ---- Taxa de desenvolvimento (aberta e visível) ----
// 0,5 % do tempo: a cada ciclo de 6000 s (100 min), 30 s mineram para a carteira do desenvolvedor, na MESMA pool que você escolheu.
// Sempre avisada no log e na tela. As carteiras entram na compilação (-DQMINER_DEV_WALLET_XMR=... / -DQMINER_DEV_WALLET_MINOTAURX=...);
// sem carteira configurada, a taxa fica desativada e a tela diz isso.
#ifndef QMINER_DEV_WALLET_XMR
#define QMINER_DEV_WALLET_XMR ""
#endif
#ifndef QMINER_DEV_WALLET_MINOTAURX
#define QMINER_DEV_WALLET_MINOTAURX ""
#endif
#ifndef QMINER_DEV_PASS_MINOTAURX
#define QMINER_DEV_PASS_MINOTAURX "c=DGB"
#endif
#ifndef QMINER_TAXA_DEV_SEG
#define QMINER_TAXA_DEV_SEG 30       // só para testes: valores diferentes mudam a porcentagem
#define QMINER_TAXA_CICLO_SEG 6000
#endif
static const unsigned TAXA_DEV_SEG = QMINER_TAXA_DEV_SEG, TAXA_CICLO_SEG = QMINER_TAXA_CICLO_SEG;  // 30 / 6000 = 0,5 %
#ifdef _WIN32
#ifndef SHUT_RDWR
#define SHUT_RDWR SD_BOTH
#endif
#endif
#ifdef QMINER_LIB
void qminer_gui_sair() { g_sair = true; }
#endif

// ---------------- utilidades ----------------
static std::string hex(const uint8_t* p, size_t n) {
  static const char* d = "0123456789abcdef"; std::string s; s.reserve(n * 2);
  for (size_t i = 0; i < n; i++) { s += d[p[i] >> 4]; s += d[p[i] & 15]; }
  return s;
}
static bool de_hex(const std::string& s, std::vector<uint8_t>& out) {
  if (s.size() % 2) return false; out.clear();
  auto v = [](char c) -> int { if (c >= '0' && c <= '9') return c - '0'; c |= 32; if (c >= 'a' && c <= 'f') return c - 'a' + 10; return -1; };
  for (size_t i = 0; i < s.size(); i += 2) { int a = v(s[i]), b = v(s[i + 1]); if (a < 0 || b < 0) return false; out.push_back((uint8_t)(a * 16 + b)); }
  return true;
}
static std::string agora_txt() {
  time_t t = time(nullptr); struct tm tm;
#ifdef _WIN32
  localtime_s(&tm, &t);
#else
  localtime_r(&t, &tm);
#endif
  char b[16]; strftime(b, sizeof b, "%H:%M:%S", &tm); return b;
}

// ---------------- registro (log) ----------------
static std::mutex g_log_mx;
static std::deque<std::string> g_log;
static void log(const std::string& m) {
  std::lock_guard<std::mutex> l(g_log_mx);
  std::string linha = agora_txt() + "  " + m;
  printf("%s\n", linha.c_str()); fflush(stdout);
#ifdef QMINER_LIB
  fprintf(stderr, "%s\n", linha.c_str()); fflush(stderr);   // APK: stderr vai para files/qminer.log (mostra o último passo antes de um crash)
#endif
  g_log.push_back(linha); if (g_log.size() > 200) g_log.pop_front();
}

// ---------------- sensores (Linux/Android) ----------------
// No APK o Android não deixa o app ler /sys/class/thermal nem /sys/class/power_supply: o serviço Java lê o BatteryManager e envia
// temperatura (°C) e carga (%) por JNI. Valor < 0 = sem leitura.
static std::atomic<double> g_tel_temp{-1}, g_tel_bat{-1};
#ifdef QMINER_LIB
void qminer_telemetria(double temp, double bat) { g_tel_temp = temp; g_tel_bat = bat; }
#endif
static bool ler_num(const std::string& c, double& v) {
  FILE* f = fopen(c.c_str(), "r"); if (!f) return false; bool ok = fscanf(f, "%lf", &v) == 1; fclose(f); return ok;
}
static double temp_sysfs() {
#ifdef _WIN32
  return -1;
#else
  if (g_tel_temp.load() >= 0) return g_tel_temp.load();
  double m = -1;
  for (int i = 0; i < 64; i++) { double v; if (ler_num("/sys/class/thermal/thermal_zone" + std::to_string(i) + "/temp", v)) { double t = v > 1000 ? v / 1000 : v; if (t > m && t < 150) m = t; } }
  return m;
#endif
}
static double bateria_sysfs() {
#ifdef _WIN32
  return -1;
#else
  if (g_tel_bat.load() >= 0) return g_tel_bat.load();
  double v;
  for (const char* b : {"battery", "BAT0", "BAT1"}) if (ler_num(std::string("/sys/class/power_supply/") + b + "/capacity", v)) return v;
  return -1;
#endif
}
static const char* TERMUX_BAT = "/data/data/com.termux/files/usr/bin/termux-battery-status";
static bool eh_android() {
#ifdef _WIN32
  return false;
#else
  return getenv("ANDROID_ROOT") || access("/system/build.prop", F_OK) == 0 || access("/data/data/com.termux", F_OK) == 0;
#endif
}
// termux-battery-status (app Termux:API): {"percentage":80,"temperature":31.2,...}
static bool bateria_termux(double& pct, double& temp) {
#ifdef _WIN32
  return false;
#else
  if (access(TERMUX_BAT, X_OK) != 0) return false;
  FILE* p = popen((std::string(TERMUX_BAT) + " 2>/dev/null").c_str(), "r"); if (!p) return false;
  std::string s; char b[512]; size_t n; while ((n = fread(b, 1, sizeof b, p)) > 0) s.append(b, n); pclose(p);
  try { json j = json::parse(s); pct = j.value("percentage", -1.0); temp = j.value("temperature", -1.0); return pct >= 0; } catch (...) { return false; }
#endif
}

// ---------------- configuração ----------------
struct Config {
  std::string pool = "gulf.moneroocean.stream:10001", carteira, senha = "qminer";  // menor dificuldade (10000) e saque mínimo baixo: bom para celular
  std::string algo = "rx/0";  // "rx/0" (RandomX, motor próprio) ou "minotaurx" (motor externo cpuminer-opt, ex.: ZPool)
  unsigned threads = 1, duty = 100, dif_fixa = 0; double max_temp = 0, bat_min = 50; bool sem_leitura_bateria_ok = false;
  std::string pin;               // "" = sem pinning; "6,7,0,1,2,3" = thread i no núcleo pin[i] (big.LITTLE: grandes primeiro)
  std::string modo = "light";    // RandomX: "light" (cache 256 MiB, padrão) ou "fast" (dataset ≈2,1 GiB; ver preparar_cache)
};
static std::string arq_config() {
  const char* h = getenv("HOME");
#ifdef _WIN32
  if (!h) h = getenv("USERPROFILE");
#endif
  return std::string(h ? h : ".") + "/.qminer-gui.json";
}
static json cfg_json(const Config& c) {
  return {{"algo", c.algo}, {"pool", c.pool}, {"carteira", c.carteira}, {"senha", c.senha}, {"threads", c.threads}, {"duty", c.duty},
          {"max_temp", c.max_temp}, {"bat_min", c.bat_min}, {"dif_fixa", c.dif_fixa}, {"sem_leitura_bateria_ok", c.sem_leitura_bateria_ok},
          {"pin", c.pin}, {"modo", c.modo}};
}
static bool carteira_valida(const std::string& w) {
  static const std::string b58 = "123456789ABCDEFGHJKLMNPQRSTUVWXYZabcdefghijkmnopqrstuvwxyz";
  if (!(w.size() == 95 || w.size() == 106)) return false;
  if (w[0] != '4' && w[0] != '8') return false;
  for (char c : w) if (b58.find(c) == std::string::npos) return false;
  return true;
}
// Valida e normaliza; devolve mensagem de erro ou "".
static std::string cfg_de_json(const json& j, Config& c) {
  try {
    c.pool = j.at("pool").get<std::string>(); c.carteira = j.at("carteira").get<std::string>();
    c.senha = j.value("senha", std::string("qminer")); c.algo = j.value("algo", std::string("rx/0"));
    c.threads = j.at("threads").get<unsigned>(); c.duty = j.at("duty").get<unsigned>();
    c.max_temp = j.at("max_temp").get<double>(); c.bat_min = j.at("bat_min").get<double>();
    c.sem_leitura_bateria_ok = j.value("sem_leitura_bateria_ok", false);
    c.dif_fixa = j.value("dif_fixa", 0u);
    c.pin = j.value("pin", std::string()); c.modo = j.value("modo", std::string("light"));
  } catch (...) { return "dados incompletos"; }
  auto p = c.pool.rfind(':');
  if (p == std::string::npos || p == 0) return "pool deve ser host:porta";
  std::string host = c.pool.substr(0, p); int porta = atoi(c.pool.substr(p + 1).c_str());
  if (porta < 1 || porta > 65535 || host.size() > 253) return "porta inválida";
  for (char ch : host) if (!isalnum((unsigned char)ch) && ch != '.' && ch != '-') return "host da pool inválido";
  if (c.algo != "rx/0" && c.algo != "minotaurx") return "algoritmo desconhecido (use rx/0 ou minotaurx)";
  if (c.algo == "minotaurx") {
    if (c.carteira.size() < 20 || c.carteira.size() > 64) return "carteira inválida (endereço da moeda de pagamento, 20 a 64 caracteres)";
    for (char ch : c.carteira) if (!isalnum((unsigned char)ch)) return "carteira: só letras e números";
  } else if (!carteira_valida(c.carteira)) return "carteira Monero inválida (95 ou 106 caracteres, começa com 4 ou 8)";
  if (c.senha.size() > 64) return "senha/nome do minerador muito longo";
  for (char ch : c.senha) if (!isalnum((unsigned char)ch) && ch != '-' && ch != '_' && ch != '.' && ch != ':' && ch != '=' && ch != ',') return "senha/nome do minerador: use letras, números, - _ . : = ,";
  unsigned hw = std::max(1u, std::thread::hardware_concurrency());
  if (c.threads < 1 || c.threads > hw) return "threads deve estar entre 1 e " + std::to_string(hw);
  if (c.duty < 10 || c.duty > 100) return "limite de energia deve estar entre 10 e 100%";
  if (c.max_temp != 0 && (c.max_temp < 30 || c.max_temp > 95)) return "temperatura máxima: 0 (desligado) ou 30 a 95 °C";
  if (c.dif_fixa != 0 && (c.dif_fixa < 1000 || c.dif_fixa > 10000000)) return "dificuldade fixa: 0 (automática) ou de 1000 a 10000000";
  if (c.bat_min < 50 || c.bat_min > 100) return "bateria mínima deve estar entre 50 e 100% (regra do projeto)";
  { std::vector<unsigned> tmp; if (!qminer::parse_pin(c.pin, tmp)) return "pin inválido (lista de núcleos, ex.: 6,7,0,1,2,3)"; }
  if (c.modo != "light" && c.modo != "fast") return "modo deve ser light ou fast";
  return "";
}

// Flags base do RandomX. No Android o JIT fica DESLIGADO por padrão: em alguns aparelhos (ex.: Motorola, Android 15) o app não pode
// executar a memória gerada pelo JIT e o processo cai com SIGSEGV (SEGV_ACCERR). Para ligar o JIT: criar o arquivo "jit" na pasta HOME.
static randomx_flags flags_base() {
  randomx_flags f = (randomx_flags)(randomx_get_flags() & ~RANDOMX_FLAG_V2);
#ifndef _WIN32
  if (eh_android()) {   // modo conservador: sem JIT, sem AES por hardware, sem páginas grandes. Cada um liga com um arquivo vazio na pasta HOME ("jit", "aes").
    const char* h = getenv("HOME"); std::string base = std::string(h ? h : ".");
    if (access((base + "/jit").c_str(), F_OK) != 0) f = (randomx_flags)(f & ~RANDOMX_FLAG_JIT);
    if (access((base + "/aes").c_str(), F_OK) != 0) f = (randomx_flags)(f & ~RANDOMX_FLAG_HARD_AES);
    f = (randomx_flags)(f & ~RANDOMX_FLAG_LARGE_PAGES);
  }
#endif
  return f;
}

// Pin efetivo: QMINER_PIN (ambiente) vence a config — permite A/B sem editar o JSON. "" = sem pinning.
static std::vector<unsigned> pin_efetivo(const Config& c) {
  std::vector<unsigned> pin;
  const char* e = getenv("QMINER_PIN");
  if (!qminer::parse_pin(e ? e : c.pin, pin)) pin.clear();
  return pin;
}
static uint64_t memoria_livre_gui() {
#ifdef _WIN32
  MEMORYSTATUSEX m; m.dwLength = sizeof m; return GlobalMemoryStatusEx(&m) ? (uint64_t)m.ullAvailPhys : 0;
#else
  if (FILE* f = fopen("/proc/meminfo", "r")) {
    char linha[256]; unsigned long long kb = 0;
    while (fgets(linha, sizeof linha, f)) if (sscanf(linha, "MemAvailable: %llu kB", &kb) == 1) break;
    fclose(f); if (kb) return kb * 1024ull;
  }
  return 0;
#endif
}

// ---------------- autoteste (vetor oficial RandomX v1) ----------------
static bool autoteste(std::string& detalhe) {
  const char* esperado = "639183aae1bf4c9a35884cb46b09cad9175f04efd7684e7262a0ac1c2f0b4e3f";
  randomx_flags f = flags_base();
  randomx_cache* c = randomx_alloc_cache(f);
  if (!c) { f = (randomx_flags)(f & ~RANDOMX_FLAG_JIT); c = randomx_alloc_cache(f); }
  if (!c) { detalhe = "não alocou o cache"; return false; }
  randomx_init_cache(c, "test key 000", 12);
  randomx_vm* vm = randomx_create_vm(f, c, nullptr);
  if (!vm) { randomx_release_cache(c); detalhe = "não criou a VM"; return false; }
  uint8_t h[RANDOMX_HASH_SIZE]; randomx_calculate_hash(vm, "This is a test", 14, h);
  randomx_destroy_vm(vm); randomx_release_cache(c);
  detalhe = hex(h, 32); return detalhe == esperado;
}

// ---------------- minerador ----------------
struct Trabalho { std::vector<uint8_t> blob; std::string job_id; uint64_t alvo = 0; uint64_t dif = 0; uint64_t geracao = 0; };

class Minerador {
 public:
  std::atomic<bool> ativo{false};
  std::atomic<uint64_t> hashes{0}, aceitas{0}, rejeitadas{0};
  std::atomic<double> hashrate{0}, temperatura{-1}, bateria{-1};
  std::atomic<bool> conectado{false};

  std::string iniciar(const Config& c) {
    std::lock_guard<std::mutex> l(ctl_mx_);
    if (ativo) return "já está minerando";
    // trava de bateria: no Android, sem leitura de bateria só com confirmação explícita
    double pct = bateria_sysfs(), t;
    if (pct < 0) bateria_termux(pct, t);
    if (eh_android() && pct < 0 && !c.sem_leitura_bateria_ok)
      return "não consegui ler a bateria (instale o app Termux:API e o pacote termux-api, ou confirme que vai vigiar a bateria)";
    if (c.max_temp > 0 && temp_sysfs() < 0) { double p2, t2; if (!bateria_termux(p2, t2) || t2 < 0) return "temperatura máxima pedida, mas não há sensor legível"; }
    cfg_ = c; hashes = 0; aceitas = 0; rejeitadas = 0; hashrate = 0; motivo_pausa_ = ""; job_geracao_ = 0;
    {
      std::lock_guard<std::mutex> lj(job_mx_); job_ = Trabalho{};
    }
    seed_atual_.clear();
    ativo = true;
    t_ini_ = relogio::now();
    { auto pin = pin_efetivo(c); std::string ps; for (unsigned x : pin) ps += (ps.empty() ? "" : ",") + std::to_string(x);
      log("iniciando: pool " + c.pool + ", " + std::to_string(c.threads) + " thread(s), energia " + std::to_string(c.duty) + "%" +
          (c.dif_fixa ? ", dificuldade fixa " + std::to_string(c.dif_fixa) : "") + ", modo " + c.modo + (ps.empty() ? "" : ", pin " + ps)); }
    for (unsigned i = 0; i < c.threads; i++) workers_.emplace_back([this, i] { trabalhar(i); });
    stratum_ = std::thread([this] { conexao(); });
    guarda_ = std::thread([this] { vigiar(); });
    if (taxa_xmr_ativa()) taxa_ = std::thread([this] { taxa(); });
    return "";
  }

  void parar() {
    std::lock_guard<std::mutex> l(ctl_mx_);
    if (!ativo) return;
    ativo = false;
    for (auto& w : workers_) w.join();
    workers_.clear();
    if (stratum_.joinable()) stratum_.join();
    if (guarda_.joinable()) guarda_.join();
    if (taxa_.joinable()) taxa_.join();
    {
      std::unique_lock<std::shared_mutex> lc(cache_mx_);
      if (dataset_) { randomx_release_dataset(dataset_); dataset_ = nullptr; }
      if (cache_) { randomx_release_cache(cache_); cache_ = nullptr; }
    }
    conectado = false; hashrate = 0;
    log("parado. Aceitas: " + std::to_string(aceitas.load()) + ", rejeitadas: " + std::to_string(rejeitadas.load()));
  }

  json estado() {
    json j;
    std::string motivo; { std::lock_guard<std::mutex> l(est_mx_); motivo = motivo_pausa_; j["pool_status"] = pool_status_; }
    uint64_t dif; { std::lock_guard<std::mutex> l(job_mx_); dif = job_.dif; }
    j["ativo"] = ativo.load(); j["conectado"] = conectado.load(); j["hashrate"] = hashrate.load();
    j["hashes"] = hashes.load(); j["aceitas"] = aceitas.load(); j["rejeitadas"] = rejeitadas.load();
    j["dificuldade"] = dif; j["pausa"] = motivo; j["temperatura"] = temperatura.load(); j["bateria"] = bateria.load();
    j["tempo"] = ativo ? (uint64_t)std::chrono::duration_cast<std::chrono::seconds>(relogio::now() - t_ini_).count() : 0;
    j["paginas_grandes"] = paginas_grandes_.load(); j["modo"] = fast_.load() ? "fast" : "light";
    return j;
  }

 private:
  Config cfg_;
  std::mutex ctl_mx_, job_mx_, est_mx_, env_mx_;
  std::shared_mutex cache_mx_;
  randomx_cache* cache_ = nullptr;
  randomx_dataset* dataset_ = nullptr;   // só no modo fast (dataset ≈2,1 GiB)
  std::atomic<bool> fast_{false};
  std::atomic<uint64_t> job_geracao_{0};  // espelho atômico de job_.geracao (evita lock por hash)
  randomx_flags flags_{};
  std::atomic<uint64_t> epoca_{0};
  std::vector<uint8_t> seed_atual_;
  Trabalho job_;
  std::atomic<bool> pausado_{false}, paginas_grandes_{false}, trocando_{false}, dev_{false}, forcar_{false};
  std::thread taxa_;
  std::string motivo_pausa_, pool_status_ = "desconectado";
  std::vector<std::thread> workers_;
  std::thread stratum_, guarda_;
  relogio::time_point t_ini_;
  sock_t sock_ = INVALID_SOCKET;
  std::atomic<uint64_t> prox_id_{2};
  std::mutex pend_mx_;
  std::vector<uint64_t> pendentes_;

  void status(const std::string& s) { std::lock_guard<std::mutex> l(est_mx_); pool_status_ = s; }

  // (Re)inicializa o cache RandomX quando a seed do trabalho muda.
  // Modo fast (dataset ≈2,1 GiB) só se pedido na config E houver RAM com margem; no Android exige
  // QMINER_FAST_OK=1 no ambiente (regra do projeto: nunca fast no Moto G54 sem decisão explícita).
  // Se qualquer passo do fast falhar, recua p/ light e avisa no log — share válida em light > crash em fast.
  bool preparar_cache(const std::vector<uint8_t>& seed) {
    if (seed == seed_atual_ && cache_) return true;
    log("preparando RandomX (seed " + hex(seed.data(), 4) + "...)");
    trocando_ = true;
    std::unique_lock<std::shared_mutex> lc(cache_mx_);
    trocando_ = false;
    const bool quer_fast = cfg_.modo == "fast" && (!eh_android() || (getenv("QMINER_FAST_OK") && std::string(getenv("QMINER_FAST_OK")) == "1"));
    if (cfg_.modo == "fast" && !quer_fast) log("modo fast pedido, mas bloqueado no Android sem QMINER_FAST_OK=1: usando light");
    if (!cache_) {
      flags_ = flags_base(); if (!eh_android()) flags_ = (randomx_flags)(flags_ | RANDOMX_FLAG_LARGE_PAGES);  // Monero = RandomX v1
      if (quer_fast) {
        const uint64_t livre = memoria_livre_gui(), precisa = 2700ull << 20;
        if (livre && livre < precisa) log("modo fast: RAM livre " + std::to_string(livre >> 20) + " MiB < " + std::to_string(precisa >> 20) + " MiB: usando light");
        else flags_ = (randomx_flags)(flags_ | RANDOMX_FLAG_FULL_MEM);
      }
      randomx_flags fc = (randomx_flags)(flags_ & ~RANDOMX_FLAG_FULL_MEM);
      cache_ = randomx_alloc_cache(fc);
      if (!cache_) { fc = (randomx_flags)(fc & ~RANDOMX_FLAG_LARGE_PAGES); cache_ = randomx_alloc_cache(fc); }
      if (!cache_) { fc = (randomx_flags)(fc & ~RANDOMX_FLAG_JIT); cache_ = randomx_alloc_cache(fc); }
      if (!cache_) { log("ERRO: memória insuficiente para o cache RandomX (256 MiB)"); return false; }
      flags_ = (randomx_flags)((flags_ & ~(RANDOMX_FLAG_LARGE_PAGES | RANDOMX_FLAG_JIT)) | (fc & (RANDOMX_FLAG_LARGE_PAGES | RANDOMX_FLAG_JIT)));
      paginas_grandes_ = flags_ & RANDOMX_FLAG_LARGE_PAGES;
    }
    randomx_init_cache(cache_, seed.data(), seed.size());
    if (flags_ & RANDOMX_FLAG_FULL_MEM) {
      if (!dataset_) {
        dataset_ = randomx_alloc_dataset(flags_);
        if (!dataset_) dataset_ = randomx_alloc_dataset((randomx_flags)(flags_ & ~RANDOMX_FLAG_LARGE_PAGES));
      }
      if (!dataset_) {
        log("modo fast: não alocou o dataset (≈2,1 GiB): recuando p/ light");
        flags_ = (randomx_flags)(flags_ & ~RANDOMX_FLAG_FULL_MEM);
      } else {
        const unsigned long total = randomx_dataset_item_count();
        const unsigned nthr = std::max(1u, cfg_.threads);
        auto pin = pin_efetivo(cfg_);
        log("inicializando dataset (" + std::to_string(total) + " itens) com " + std::to_string(nthr) + " thread(s)...");
        std::vector<std::thread> ts;
        for (unsigned i = 0; i < nthr; i++) {
          unsigned long ini = (unsigned long)((uint64_t)total * i / nthr), fim = (unsigned long)((uint64_t)total * (i + 1) / nthr);
          ts.emplace_back([this, ini, fim, i, pin] { if (!pin.empty()) qminer::pin_atual(qminer::pin_cpu(pin, i)); randomx_init_dataset(dataset_, cache_, ini, fim - ini); });
        }
        for (auto& t : ts) t.join();
      }
    }
    fast_ = (flags_ & RANDOMX_FLAG_FULL_MEM) && dataset_;
    seed_atual_ = seed; epoca_++;
    log(std::string("RandomX pronto (modo ") + (fast_ ? "fast" : "light") + ", JIT " + ((flags_ & RANDOMX_FLAG_JIT) ? "sim" : "não") + ", AES hardware " + ((flags_ & RANDOMX_FLAG_HARD_AES) ? "sim" : "não") + ", páginas grandes " + (paginas_grandes_ ? "sim" : "não") + ")");
    return true;
  }

  void trabalhar(unsigned idx) {
    { auto pin = pin_efetivo(cfg_); if (!pin.empty() && !qminer::pin_atual(qminer::pin_cpu(pin, idx)))
        log("AVISO: thread " + std::to_string(idx) + " não fixou no núcleo " + std::to_string(qminer::pin_cpu(pin, idx)) + " (segue sem pinning)"); }
    randomx_vm* vm = nullptr; uint64_t minha_epoca = 0, minha_geracao = 0;
    Trabalho j; uint32_t nonce = 0; uint8_t h[RANDOMX_HASH_SIZE];
    auto janela = relogio::now();
    while (ativo) {
      if (pausado_ || epoca_ == 0 || trocando_) { std::this_thread::sleep_for(std::chrono::milliseconds(250)); janela = relogio::now(); continue; }
      if (cfg_.duty < 100 && relogio::now() - janela >= std::chrono::milliseconds(cfg_.duty)) {
        std::this_thread::sleep_until(janela + std::chrono::milliseconds(100)); janela = relogio::now();
      }
      std::shared_lock<std::shared_mutex> lc(cache_mx_);
      if (!cache_) continue;
      if (minha_epoca != epoca_) {
        if (!vm) {
          randomx_flags fv = flags_;
          vm = randomx_create_vm(fv, fast_ ? nullptr : cache_, fast_ ? dataset_ : nullptr);
          if (!vm && (fv & RANDOMX_FLAG_LARGE_PAGES)) vm = randomx_create_vm((randomx_flags)(fv & ~RANDOMX_FLAG_LARGE_PAGES), fast_ ? nullptr : cache_, fast_ ? dataset_ : nullptr);
          if (!vm) { log("ERRO: thread " + std::to_string(idx) + " não criou a VM"); return; }
          log("thread " + std::to_string(idx) + ": VM criada, vai calcular o primeiro hash");
        } else if (fast_) randomx_vm_set_dataset(vm, dataset_);
        else randomx_vm_set_cache(vm, cache_);
        minha_epoca = epoca_;
      }
      if (job_geracao_.load(std::memory_order_acquire) != minha_geracao) {  // só trava quando o trabalho muda
        std::lock_guard<std::mutex> l(job_mx_);
        if (job_.geracao != minha_geracao) { j = job_; minha_geracao = job_.geracao; nonce = idx; }
      }
      if (j.blob.size() < 43) { lc.unlock(); std::this_thread::sleep_for(std::chrono::milliseconds(100)); continue; }
      memcpy(j.blob.data() + 39, &nonce, 4);  // nonce little-endian (CPU LE)
      randomx_calculate_hash(vm, j.blob.data(), j.blob.size(), h);
      if (hashes++ == 0) log("primeiro hash calculado");
      uint64_t v; memcpy(&v, h + 24, 8);
      if (v < j.alvo) enviar_share(j.job_id, nonce, h);
      nonce += cfg_.threads;
    }
    if (vm) randomx_destroy_vm(vm);
  }

  // Vigia: hashrate (janela de 10 s), temperatura (histerese 2 °C) e bateria (mínimo; volta com +2%).
  void vigiar() {
    std::deque<std::pair<relogio::time_point, uint64_t>> amostras;
    bool pausa_temp = false, pausa_bat = false; int ciclo = 0; double pct_t = -1, temp_t = -1;
    while (ativo) {
      auto t = relogio::now();
      amostras.push_back({t, hashes.load()});
      while (amostras.size() > 1 && t - amostras.front().first > std::chrono::seconds(10)) amostras.pop_front();
      double s = std::chrono::duration<double>(t - amostras.front().first).count();
      hashrate = s > 0.5 ? (amostras.back().second - amostras.front().second) / s : 0;

      if (ciclo % 30 == 0) bateria_termux(pct_t, temp_t);  // Termux:API é lento: a cada 30 s
      double tc = temp_sysfs(); if (tc < 0) tc = temp_t;
      double pb = bateria_sysfs(); if (pb < 0) pb = pct_t;
      temperatura = tc; bateria = pb;
      if (cfg_.max_temp > 0 && tc >= 0) { if (!pausa_temp && tc >= cfg_.max_temp) pausa_temp = true; else if (pausa_temp && tc <= cfg_.max_temp - 2) pausa_temp = false; }
      if (pb >= 0) { if (!pausa_bat && pb < cfg_.bat_min) pausa_bat = true; else if (pausa_bat && pb >= cfg_.bat_min + 2) pausa_bat = false; }
      std::string m = pausa_bat ? "bateria " + std::to_string((int)pb) + "% abaixo de " + std::to_string((int)cfg_.bat_min) + "%"
                    : pausa_temp ? "temperatura " + std::to_string((int)tc) + " °C (volta em " + std::to_string((int)cfg_.max_temp - 2) + " °C)" : "";
      bool p = !m.empty();
      if (p != pausado_.load()) log(p ? "PAUSA: " + m : "retomando a mineração");
      pausado_ = p;
      { std::lock_guard<std::mutex> l(est_mx_); motivo_pausa_ = m; }
      ciclo++;
      for (int k = 0; k < 10 && ativo; k++) std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
  }

  std::atomic<int64_t> ultimo_envio_{0};
  bool enviar(const json& j) {
    std::string s = j.dump() + "\n";
    std::lock_guard<std::mutex> l(env_mx_);
    ultimo_envio_ = std::chrono::duration_cast<std::chrono::seconds>(relogio::now().time_since_epoch()).count();
    if (sock_ == INVALID_SOCKET) return false;
    size_t off = 0;
    while (off < s.size()) { int n = send(sock_, s.data() + off, (int)(s.size() - off), 0); if (n <= 0) return false; off += n; }
    return true;
  }
  std::string rpc_id_;
  bool rapido_ = false;  // última queda foi fechamento normal pela pool (após ≥ 60 s conectado: evita laço se a pool recusar)
  relogio::time_point login_em_{};
  void enviar_share(const std::string& job_id, uint32_t nonce, const uint8_t* h) {
    uint64_t id = prox_id_++;
    { std::lock_guard<std::mutex> l(pend_mx_); pendentes_.push_back(id); }
    std::string rid; { std::lock_guard<std::mutex> l(est_mx_); rid = rpc_id_; }
    enviar({{"id", id}, {"jsonrpc", "2.0"}, {"method", "submit"},
            {"params", {{"id", rid}, {"job_id", job_id}, {"nonce", hex((const uint8_t*)&nonce, 4)}, {"result", hex(h, 32)}}}});
  }

  void novo_trabalho(const json& p) {
    std::string algo = p.value("algo", std::string("rx/0"));
    if (algo != "rx/0") { log("trabalho ignorado: algoritmo " + algo + " (este minerador só faz rx/0 = Monero)"); return; }
    std::vector<uint8_t> blob, seed, tb;
    if (!de_hex(p.value("blob", ""), blob) || blob.size() < 43 || !de_hex(p.value("seed_hash", ""), seed) || seed.size() != 32 ||
        !de_hex(p.value("target", ""), tb) || (tb.size() != 4 && tb.size() != 8)) { log("trabalho inválido recebido da pool"); return; }
    uint64_t alvo;
    if (tb.size() == 4) { uint32_t t32; memcpy(&t32, tb.data(), 4); alvo = t32 ? 0xFFFFFFFFFFFFFFFFULL / (0xFFFFFFFFULL / t32) : 0; }
    else memcpy(&alvo, tb.data(), 8);
    if (!preparar_cache(seed)) { ativo = false; return; }
    std::lock_guard<std::mutex> l(job_mx_);
    job_.blob = blob; job_.job_id = p.value("job_id", ""); job_.alvo = alvo; job_.dif = alvo ? 0xFFFFFFFFFFFFFFFFULL / alvo : 0; job_.geracao++;
    job_geracao_.store(job_.geracao, std::memory_order_release);
    if (job_.geracao == 1 || job_.geracao % 20 == 0) log("novo trabalho (dificuldade " + std::to_string(job_.dif) + ", altura " + std::to_string(p.value("height", 0)) + ")");
  }

  static std::string msg_erro(const json& e) {
    if (e.is_string()) return e.get<std::string>();
    if (e.is_object() && e.contains("message") && e["message"].is_string()) return e["message"].get<std::string>();
    return e.dump();
  }
  void tratar(const std::string& linha) {
    json j; try { j = json::parse(linha); } catch (...) { log("resposta inválida da pool"); return; }
    if (j.contains("method")) {
      if (j["method"] == "job" && j.contains("params") && j["params"].is_object()) { try { novo_trabalho(j["params"]); } catch (...) { log("trabalho com formato inesperado"); } }
      return;
    }
    uint64_t id = j.contains("id") && j["id"].is_number_unsigned() ? j["id"].get<uint64_t>() : 0;
    const bool erro = j.contains("error") && !j["error"].is_null();
    if (id == 1) {  // resposta do login
      if (erro) { log("login recusado: " + msg_erro(j["error"])); status("login recusado"); conectado = false; return; }
      if (!j.contains("result") || !j["result"].is_object()) { log("login: resposta sem resultado"); return; }
      { std::lock_guard<std::mutex> l(est_mx_); rpc_id_ = j["result"].value("id", ""); }
      conectado = true; login_em_ = relogio::now(); status("conectado"); log("login aceito pela pool");
      if (j["result"].contains("job") && j["result"]["job"].is_object()) { try { novo_trabalho(j["result"]["job"]); } catch (...) { log("trabalho com formato inesperado"); } }
      return;
    }
    bool era_share = false;
    { std::lock_guard<std::mutex> l(pend_mx_); auto it = std::find(pendentes_.begin(), pendentes_.end(), id); if (it != pendentes_.end()) { pendentes_.erase(it); era_share = true; } }
    if (!era_share) return;
    if (!erro && j.contains("result") && j["result"].is_object() && j["result"].value("status", "") == "OK") {
      if (!dev_) { aceitas++; log("share ACEITA (" + std::to_string(aceitas.load()) + ")"); } else log("share da taxa de desenvolvimento aceita");
    } else if (dev_) { log("share da taxa de desenvolvimento rejeitada"); } else { rejeitadas++; log("share rejeitada: " + (erro ? msg_erro(j["error"]) : std::string("sem status OK"))); }
  }

  void conexao() {
    auto p = cfg_.pool.rfind(':'); std::string host = cfg_.pool.substr(0, p), porta = cfg_.pool.substr(p + 1);
    while (ativo) {
      status("conectando"); log("conectando em " + cfg_.pool);
      struct addrinfo hints{}, *res = nullptr; hints.ai_family = AF_UNSPEC; hints.ai_socktype = SOCK_STREAM;
      sock_t s = INVALID_SOCKET;
      if (getaddrinfo(host.c_str(), porta.c_str(), &hints, &res) == 0) {
        for (auto* a = res; a && s == INVALID_SOCKET; a = a->ai_next) {
          s = socket(a->ai_family, a->ai_socktype, a->ai_protocol);
          if (s == INVALID_SOCKET) continue;
          if (connect(s, a->ai_addr, (int)a->ai_addrlen) != 0) { FECHAR(s); s = INVALID_SOCKET; }
        }
        freeaddrinfo(res);
      }
      if (s == INVALID_SOCKET) { status("sem conexão (nova tentativa em 15 s)"); log("não conectou em " + cfg_.pool); esperar(15); continue; }
#ifdef _WIN32
      DWORD to = 1000; setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char*)&to, sizeof to);
#else
      struct timeval to{1, 0}; setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &to, sizeof to);
#endif
      int um = 1; setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (const char*)&um, sizeof um);
      { std::lock_guard<std::mutex> l(env_mx_); sock_ = s; }
      enviar({{"id", 1}, {"jsonrpc", "2.0"}, {"method", "login"},
              {"params", {{"login", dev_ ? std::string(QMINER_DEV_WALLET_XMR) : (cfg_.dif_fixa ? cfg_.carteira + "+" + std::to_string(cfg_.dif_fixa) : cfg_.carteira)}, {"pass", dev_ ? std::string("qminer-dev") : cfg_.senha}, {"agent", AGENTE}, {"algo", {"rx/0"}}}}});
      std::string buf; char b[4096]; auto ultimo_dado = relogio::now();
      while (ativo) {
        int n = recv(s, b, sizeof b, 0);
        if (n > 0) {
          ultimo_dado = relogio::now(); buf.append(b, n);
          size_t pos; while ((pos = buf.find('\n')) != std::string::npos) { std::string l = buf.substr(0, pos); buf.erase(0, pos + 1); if (!l.empty()) tratar(l); }
          if (buf.size() > 1 << 20) { log("resposta grande demais da pool"); break; }
        } else if (n == 0) { log("a pool fechou a conexão"); rapido_ = conectado && relogio::now() - login_em_ > std::chrono::seconds(60); break; }
        else {
#ifdef _WIN32
          int e = WSAGetLastError(); if (e != WSAETIMEDOUT) { log("erro de rede"); break; }
#else
          if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) { log("erro de rede"); break; }
#endif
          if (relogio::now() - ultimo_dado > std::chrono::minutes(10)) { log("pool em silêncio há 10 min: reconectando"); break; }
        }
        // keepalive: a pool derruba o minerador sem contato recente (dificuldade alta = poucas shares) — pedimos getjob a cada 60 s
        {
          int64_t ag = std::chrono::duration_cast<std::chrono::seconds>(relogio::now().time_since_epoch()).count();
          std::string rid; { std::lock_guard<std::mutex> l(est_mx_); rid = rpc_id_; }
          if (conectado && !rid.empty() && ag - ultimo_envio_ >= 60)
            // nodejs-pool (SupportXMR) só renova o "visto por último" do minerador em getjob/submit; keepalived não conta
            enviar({{"id", prox_id_++}, {"jsonrpc", "2.0"}, {"method", "getjob"}, {"params", {{"id", rid}}}});
        }
      }
      { std::lock_guard<std::mutex> l(env_mx_); sock_ = INVALID_SOCKET; }
      FECHAR(s); conectado = false;
      if (forcar_.exchange(false)) rapido_ = true;
      // a SupportXMR fecha a cada ~5 min quem não manda share (dificuldade alta): volta em 1 s para não perder hashes
      if (ativo) { const bool r = rapido_; rapido_ = false; status(r ? "reconectando" : "reconectando em 10 s"); esperar(r ? 1 : 10); }
    }
    status("desconectado");
  }
  // Taxa de desenvolvimento: troca a conexão para a carteira do desenvolvedor por TAXA_DEV_SEG a cada TAXA_CICLO_SEG.
  static bool taxa_xmr_ativa() { return carteira_valida(QMINER_DEV_WALLET_XMR); }
  void derrubar_conexao() { forcar_ = true; std::lock_guard<std::mutex> l(env_mx_); if (sock_ != INVALID_SOCKET) shutdown(sock_, SHUT_RDWR); }
  void taxa() {
    while (ativo) {
      esperar((int)(TAXA_CICLO_SEG - TAXA_DEV_SEG));
      if (!ativo) break;
      log("[taxa de desenvolvimento 0,5%] " + std::to_string(TAXA_DEV_SEG) + " s para a carteira do desenvolvedor");
      dev_ = true; derrubar_conexao(); esperar((int)TAXA_DEV_SEG);
      dev_ = false; derrubar_conexao(); log("[taxa de desenvolvimento] fim: voltando para a sua carteira");
    }
    dev_ = false;
  }
  void esperar(int seg) { for (int i = 0; i < seg * 10 && ativo; i++) std::this_thread::sleep_for(std::chrono::milliseconds(100)); }
};

// ---------------- interface (HTML embutido) ----------------
static const char* PAGINA = R"HTML(<!doctype html><html lang="pt-BR"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1"><title>QuantumMiner</title><style>
*{box-sizing:border-box}body{margin:0;background:#0b1020;color:#e8ecf5;font:15px/1.45 system-ui,sans-serif}
main{max-width:560px;margin:0 auto;padding:16px}h1{font-size:22px;margin:4px 0 12px}h1 small{color:#8a93ad;font-size:13px}
.card{background:#151c33;border-radius:14px;padding:14px;margin:0 0 12px}.big{font-size:38px;font-weight:700;color:#22d3ee}
.grid{display:grid;grid-template-columns:1fr 1fr;gap:8px}.k{color:#8a93ad;font-size:12px}.v{font-size:17px;font-weight:600}
label{display:block;margin:10px 0 4px;color:#b8c0d6;font-size:13px}input{width:100%;padding:11px;border-radius:10px;border:1px solid #2a3558;background:#0e1530;color:#e8ecf5;font-size:15px}
.row{display:flex;gap:8px}.row>*{flex:1}button{width:100%;padding:14px;border:0;border-radius:12px;font-size:16px;font-weight:700;margin-top:10px}
#ini{background:#22d3ee;color:#04121a}#par{background:#ef4444;color:#fff}#tst{background:#2a3558;color:#e8ecf5}
#pausa{color:#fbbf24;font-weight:600}#err{color:#f87171;min-height:1em}.ok{color:#4ade80}pre{white-space:pre-wrap;font-size:12px;color:#aab3cc;max-height:240px;overflow:auto;margin:0}
.chk{display:flex;gap:8px;align-items:center;margin-top:10px;color:#b8c0d6;font-size:13px}.chk input{width:auto}</style></head><body><main>
<h1>AlexeVS QuantumMiner <small>v__VERSAO__ · Monero (RandomX)</small></h1>
<div class="card"><div class="k">velocidade (média 10 s)</div><div class="big" id="hr">—</div><div id="pausa"></div>
<div class="grid" style="margin-top:8px"><div><div class="k">shares aceitas</div><div class="v ok" id="ac">0</div></div>
<div><div class="k">rejeitadas</div><div class="v" id="rj">0</div></div><div><div class="k">pool</div><div class="v" id="ps">—</div></div>
<div><div class="k">dificuldade</div><div class="v" id="df">—</div></div><div><div class="k">temperatura</div><div class="v" id="tp">—</div></div>
<div><div class="k">bateria</div><div class="v" id="bt">—</div></div><div><div class="k">tempo</div><div class="v" id="tm">—</div></div>
<div><div class="k">hashes</div><div class="v" id="hs">0</div></div></div></div>
<div class="card"><label>Pool (host:porta, sem TLS)</label><input id="pool" list="pools"><datalist id="pools">
<option value="gulf.moneroocean.stream:10001"><option value="pool.supportxmr.com:3333"><option value="pool.hashvault.pro:80"><option value="minotaurx.na.mine.zpool.ca:7019"></datalist>
<label>Algoritmo</label><select id="algo"><option value="rx/0">RandomX (Monero) — motor próprio</option><option value="minotaurx">MinotaurX (ZPool) — motor cpuminer-opt</option></select>
<label>Sua carteira (Monero para RandomX; endereço BTC etc. para ZPool)</label><input id="carteira" placeholder="4... ou 8..." autocomplete="off" spellcheck="false">
<label>Nome deste aparelho (vai como senha na pool)</label><input id="senha">
<div class="row"><div><label>Threads (máx. __HW__)</label><input id="threads" type="number" min="1" max="__HW__"></div>
<div><label>Energia (% do tempo)</label><input id="duty" type="number" min="10" max="100"></div></div>
<div class="row"><div><label>Temp. máxima °C (0 = desligado)</label><input id="max_temp" type="number" min="0" max="95"></div>
<div><label>Bateria mínima %</label><input id="bat_min" type="number" min="50" max="100"></div></div>
<label>Dificuldade fixa (0 = da pool; celular: 1000 a 5000)</label><input id="dif_fixa" type="number" min="0" max="10000000">
<div class="row"><div><label>Pin de núcleos (vazio = SO escolhe; G54: 6,7,0,1,2,3)</label><input id="pin" placeholder="6,7,0,1,2,3"></div>
<div><label>Modo RandomX</label><select id="modo"><option value="light">light (256 MiB)</option><option value="fast">fast (dataset ≈2,1 GiB)</option></select></div></div>
<label class="chk"><input type="checkbox" id="sem_leitura_bateria_ok"> Sem leitura de bateria: eu vigio a bateria</label>
<div id="err"></div><button id="ini">Iniciar mineração</button><button id="par">Parar</button><button id="tst">Autoteste RandomX</button></div>
<div class="card"><div class="k">registro</div><pre id="log"></pre></div>
<p class="k">Taxa de desenvolvimento: __TAXA__ Só minera quando você aperta Iniciar. Fechar o programa para tudo.</p></main><script>
const T="__TOKEN__",H={"X-Token":T,"Content-Type":"application/json"},$=i=>document.getElementById(i);
const campos=["algo","pool","carteira","senha","threads","duty","max_temp","bat_min","dif_fixa","pin","modo"];
async function api(c,b){const r=await fetch("/api/"+c,{method:b===undefined?"GET":"POST",headers:H,body:b===undefined?undefined:JSON.stringify(b)});return r.json()}
function fmt(s){s=+s;const h=Math.floor(s/3600),m=Math.floor(s%3600/60);return h+"h"+String(m).padStart(2,"0")+"m"}
async function carregar(){const c=await api("config");for(const k of campos)$(k).value=c[k];$("sem_leitura_bateria_ok").checked=!!c.sem_leitura_bateria_ok}
async function atualizar(){try{const e=await api("estado");$("hr").textContent=e.ativo?e.hashrate.toFixed(1)+" H/s":"parado";
$("ac").textContent=e.aceitas;$("rj").textContent=e.rejeitadas;$("ps").textContent=e.pool_status;$("df").textContent=e.dificuldade||"—";
$("tp").textContent=e.temperatura>=0?e.temperatura.toFixed(0)+" °C":"sem sensor";$("bt").textContent=e.bateria>=0?e.bateria.toFixed(0)+"%":"sem leitura";
$("tm").textContent=e.ativo?fmt(e.tempo):"—";$("hs").textContent=e.hashes;$("pausa").textContent=e.pausa?"⏸ Pausado: "+e.pausa:"";
$("log").textContent=e.log.join("\n");$("ini").disabled=e.ativo;$("par").disabled=!e.ativo}catch(x){$("hr").textContent="sem conexão com o programa"}}
$("ini").onclick=async()=>{const b={};for(const k of campos)b[k]=["threads","duty","max_temp","bat_min","dif_fixa"].includes(k)?Number($(k).value):$(k).value.trim();
b.sem_leitura_bateria_ok=$("sem_leitura_bateria_ok").checked;const r=await api("iniciar",b);$("err").textContent=r.erro||"";atualizar()};
$("par").onclick=async()=>{$("par").disabled=true;await api("parar",{});atualizar()};
$("tst").onclick=async()=>{$("err").textContent="testando...";const r=await api("autoteste",{});$("err").textContent=r.erro||(r.ok?"✔ RandomX igual ao vetor oficial":"✘ falhou: "+r.hash)};
carregar();atualizar();setInterval(atualizar,2000);</script>
<p style="font-size:11px;color:#889;margin-top:18px">Baseado em RandomX (tevador / The Monero Project, BSD-3), nlohmann/json (Niels Lohmann, MIT) e, para MinotaurX, cpuminer-opt (Jay D Dee e colaboradores, GPLv2) com yespower (Colin Percival, Alexander Peslyak). Créditos completos: CREDITOS.md</p></body></html>)HTML";

// ---------------- servidor HTTP local ----------------
static std::string g_token;
static unsigned g_porta = 8088;
static void responder(sock_t c, int cod, const std::string& tipo, const std::string& corpo) {
  std::string st = cod == 200 ? "OK" : cod == 403 ? "Forbidden" : cod == 404 ? "Not Found" : "Bad Request";
  std::string r = "HTTP/1.1 " + std::to_string(cod) + " " + st + "\r\nContent-Type: " + tipo + "\r\nContent-Length: " + std::to_string(corpo.size()) +
                  "\r\nCache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\nX-Frame-Options: DENY\r\nReferrer-Policy: no-referrer\r\nConnection: close\r\n\r\n" + corpo;
  size_t off = 0; while (off < r.size()) { int n = send(c, r.data() + off, (int)(r.size() - off), 0); if (n <= 0) break; off += n; }
}
static std::string minusc(std::string s) { for (auto& ch : s) ch = (char)tolower((unsigned char)ch); return s; }


// ---------------- motor externo (minotaurx via cpuminer-opt) ----------------
// Roda o cpuminer-opt (GPLv2, https://github.com/JayDDee/cpuminer-opt) como processo filho, sem shell:
// os argumentos vão direto ao execv, já validados (host, carteira, senha só com caracteres seguros).
#ifndef _WIN32
#include <sys/wait.h>
#include <sys/resource.h>
#include <fcntl.h>
class MotorExterno {
 public:
  std::atomic<bool> ativo{false};
  std::atomic<uint64_t> aceitas{0}, rejeitadas{0};
  std::atomic<double> hashrate{0}, temperatura{-1}, bateria{-1};
  std::string pausa() { std::lock_guard<std::mutex> l(pausa_mx_); return motivo_; }
  static bool taxa_ativa() { std::string w = QMINER_DEV_WALLET_MINOTAURX; if (w.size() < 20 || w.size() > 64) return false; for (char ch : w) if (!isalnum((unsigned char)ch)) return false; return true; }
  static std::string achar_binario() {
    if (const char* e = getenv("QMINER_MOTOR")) if (access(e, X_OK) == 0) return e;
    char b[4096]; ssize_t n = readlink("/proc/self/exe", b, sizeof b - 1);
    if (n > 0) { b[n] = 0; std::string d(b); d = d.substr(0, d.rfind('/')); for (const char* nome : {"/cpuminer-opt", "/cpuminer"}) if (access((d + nome).c_str(), X_OK) == 0) return d + nome; }
    return "";
  }
  std::string iniciar(const Config& c) {
    std::lock_guard<std::mutex> l(mx_);
    if (ativo) return "já está minerando";
    bin_ = achar_binario();
    if (bin_.empty()) return "motor minotaurx não encontrado: coloque o 'cpuminer-opt' (ou 'cpuminer') ao lado do qminer-gui, ou defina QMINER_MOTOR";
    // trava de segurança (igual ao RandomX): no Android, sem leitura de bateria só com confirmação explícita
    if (eh_android() && bateria_sysfs() < 0 && !c.sem_leitura_bateria_ok) return "não consegui ler a bateria (o app lê pelo Android; confirme que vai vigiar a bateria)";
    if (c.max_temp > 0 && temp_sysfs() < 0) return "temperatura máxima pedida, mas não há sensor legível";
    cfg_ = c; aceitas = 0; rejeitadas = 0; hashrate = 0; pausado_ = false; { std::lock_guard<std::mutex> l(pausa_mx_); motivo_ = ""; }
    std::string e = lancar(c.carteira, c.senha, false); if (!e.empty()) return e;
    ativo = true;
    vigia_ = std::thread([this] { vigiar(); });
    log("minotaurx iniciado: " + c.pool + ", " + std::to_string(c.threads) + " thread(s) (motor " + bin_ + ")");
    if (taxa_ativa()) taxa_ = std::thread([this] { ciclo_taxa(); });
    return "";
  }
  void parar() {
    std::lock_guard<std::mutex> l(mx_);
    if (!ativo) return;
    ativo = false;
    if (taxa_.joinable()) taxa_.join();
    if (vigia_.joinable()) vigia_.join();
    matar(); hashrate = 0; pausado_ = false; { std::lock_guard<std::mutex> l(pausa_mx_); motivo_ = ""; }
    log("minotaurx parado. Aceitas: " + std::to_string(aceitas.load()) + ", rejeitadas: " + std::to_string(rejeitadas.load()));
  }
 private:
  std::mutex mx_, proc_mx_, pausa_mx_; Config cfg_; std::string bin_, motivo_; pid_t pid_ = -1; int fd_ = -1; std::thread leitor_, taxa_, vigia_; std::atomic<bool> dev_{false}, pausado_{false};
  // Vigia: temperatura máxima (histerese 2 °C) e bateria mínima (volta com +2 %). Pausa = SIGSTOP no cpuminer-opt; retoma com SIGCONT.
  void vigiar() {
    bool pausa_t = false, pausa_b = false;
    while (ativo) {
      double tc = temp_sysfs(), pb = bateria_sysfs(); temperatura = tc; bateria = pb;
      if (cfg_.max_temp > 0 && tc >= 0) { if (!pausa_t && tc >= cfg_.max_temp) pausa_t = true; else if (pausa_t && tc <= cfg_.max_temp - 2) pausa_t = false; }
      if (pb >= 0) { if (!pausa_b && pb < cfg_.bat_min) pausa_b = true; else if (pausa_b && pb >= cfg_.bat_min + 2) pausa_b = false; }
      std::string m = pausa_b ? "bateria " + std::to_string((int)pb) + "% abaixo de " + std::to_string((int)cfg_.bat_min) + "%"
                    : pausa_t ? "temperatura " + std::to_string((int)tc) + " °C (volta em " + std::to_string((int)cfg_.max_temp - 2) + " °C)" : "";
      bool p = !m.empty();
      if (p != pausado_.load()) {
        log(p ? "PAUSA: " + m : "retomando a mineração");
        pausado_ = p; if (p) hashrate = 0;
        std::lock_guard<std::mutex> l(proc_mx_); if (pid_ > 0) kill(pid_, p ? SIGSTOP : SIGCONT);
      }
      { std::lock_guard<std::mutex> l(pausa_mx_); motivo_ = m; }
      for (int k = 0; k < 20 && ativo; k++) usleep(100000);
    }
  }
  // Sobe o cpuminer-opt como processo filho (sem shell; argumentos já validados).
  std::string lancar(const std::string& carteira, const std::string& senha, bool dev) {
    std::lock_guard<std::mutex> l(proc_mx_);
    int fd[2]; if (pipe(fd) != 0) return "falha ao criar pipe";
    std::string url = "stratum+tcp://" + cfg_.pool, thr = std::to_string(cfg_.threads);
    // Pinning do motor externo: máscara p/ o --cpu-affinity do cpuminer-opt (conferir no --help dele;
    // só entra se houver pin na config/QMINER_PIN). QMINER_NICE troca o nice do filho (padrão 10, como antes).
    std::string mascara = qminer::pin_mascara_hex(pin_efetivo(cfg_));
    int nice_v = 10; if (const char* e = getenv("QMINER_NICE")) { int v = atoi(e); if (v >= 0 && v <= 19) nice_v = v; }
    pid_t pid = fork();
    if (pid < 0) { close(fd[0]); close(fd[1]); return "falha ao iniciar o motor"; }
    if (pid == 0) {
      dup2(fd[1], 1); dup2(fd[1], 2); close(fd[0]); close(fd[1]);
      setpriority(PRIO_PROCESS, 0, nice_v);
      std::vector<const char*> av = {bin_.c_str(), "-a", "minotaurx", "-o", url.c_str(), "-u", carteira.c_str(), "-p", senha.c_str(), "-t", thr.c_str(), "--no-color"};
      if (!mascara.empty()) { av.push_back("--cpu-affinity"); av.push_back(mascara.c_str()); }
      av.push_back(nullptr);
      execv(bin_.c_str(), (char* const*)av.data()); _exit(127);
    }
    close(fd[1]); pid_ = pid; fd_ = fd[0]; dev_ = dev;
    if (pausado_) kill(pid, SIGSTOP);   // a taxa de desenvolvimento troca o processo: continua pausado se estava pausado
    leitor_ = std::thread([this, f = fd[0]] { ler(f); });
    return "";
  }
  void matar() {
    std::lock_guard<std::mutex> l(proc_mx_);
    if (pid_ <= 0) return;
    kill(pid_, SIGCONT); kill(pid_, SIGTERM);
    for (int i = 0; i < 30; i++) { if (waitpid(pid_, nullptr, WNOHANG) != 0) { pid_ = -1; break; } usleep(100000); }
    if (pid_ > 0) { kill(pid_, SIGKILL); waitpid(pid_, nullptr, 0); pid_ = -1; }
    if (leitor_.joinable()) leitor_.join();
    close(fd_); fd_ = -1;
  }
  void espera(unsigned seg) { for (unsigned i = 0; i < seg * 10 && ativo; i++) usleep(100000); }
  // Taxa de desenvolvimento (0,5 %): TAXA_DEV_SEG a cada TAXA_CICLO_SEG, mesma pool, sempre registrada no log.
  void ciclo_taxa() {
    while (ativo) {
      espera(TAXA_CICLO_SEG - TAXA_DEV_SEG); if (!ativo) break;
      log("[taxa de desenvolvimento 0,5%] " + std::to_string(TAXA_DEV_SEG) + " s para a carteira do desenvolvedor");
      matar(); if (!lancar(QMINER_DEV_WALLET_MINOTAURX, QMINER_DEV_PASS_MINOTAURX, true).empty()) { log("[taxa] falha ao iniciar; voltando"); }
      espera(TAXA_DEV_SEG);
      matar(); if (ativo) { lancar(cfg_.carteira, cfg_.senha, false); log("[taxa de desenvolvimento] fim: voltando para a sua carteira"); }
    }
  }
  void linha(const std::string& s) {
    std::string baixa; for (char ch : s) baixa += (char)tolower((unsigned char)ch);
    if (!dev_) {
      if (baixa.find("rejected") != std::string::npos && baixa.find("accepted") == std::string::npos) rejeitadas++;
      else if (baixa.find("accepted") != std::string::npos) aceitas++;
    }
    size_t t = baixa.find("total:");
    if (t != std::string::npos) { double v = atof(baixa.c_str() + t + 6); size_t hs = baixa.find("h/s", t); if (hs != std::string::npos && hs > 0) { char u = baixa[hs - 1]; if (u == 'k') v *= 1e3; else if (u == 'm') v *= 1e6; } hashrate = v; }
    log(std::string(dev_ ? "[motor/taxa] " : "[motor] ") + s.substr(0, 160));
  }
  void ler(int fd) {
    std::string acc; char b[1024];
    while (true) {
      ssize_t n = read(fd, b, sizeof b); if (n <= 0) break;
      acc.append(b, n); size_t p;
      while ((p = acc.find('\n')) != std::string::npos) { linha(acc.substr(0, p)); acc.erase(0, p + 1); }
    }
  }
};
#else
class MotorExterno {
 public:
  std::atomic<bool> ativo{false}; std::atomic<uint64_t> aceitas{0}, rejeitadas{0}; std::atomic<double> hashrate{0}, temperatura{-1}, bateria{-1};
  std::string pausa() { return ""; }
  static bool taxa_ativa() { return false; }
  std::string iniciar(const Config&) { return "minotaurx ainda não está disponível no Windows"; }
  void parar() {}
};
#endif
static MotorExterno g_motor;

static std::string taxa_texto() {
  const bool xmr = carteira_valida(QMINER_DEV_WALLET_XMR), mx = MotorExterno::taxa_ativa();
  if (!xmr && !mx) return "desativada (esta compilação não tem carteira do desenvolvedor).";
  return "0,5% do tempo (" + std::to_string(TAXA_DEV_SEG) + " s a cada " + std::to_string(TAXA_CICLO_SEG / 60) + " min mineram para o desenvolvedor, na mesma pool). " +
         std::string(xmr ? "RandomX: ativa. " : "RandomX: desativada. ") + (mx ? "MinotaurX: ativa. " : "MinotaurX: desativada. ") + "Cada troca aparece no log.";
}
static void atender(sock_t c, Minerador& m, Config& cfg) {
#ifdef _WIN32
  DWORD to = 5000; setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, (const char*)&to, sizeof to);
#else
  struct timeval to{5, 0}; setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, &to, sizeof to);
#endif
  std::string req; char b[4096]; size_t fim_cab = std::string::npos;
  while (req.size() < 65536 && (fim_cab = req.find("\r\n\r\n")) == std::string::npos) { int n = recv(c, b, sizeof b, 0); if (n <= 0) return; req.append(b, n); }
  if (fim_cab == std::string::npos) return;
  std::istringstream cab(req.substr(0, fim_cab)); std::string metodo, alvo, ver; cab >> metodo >> alvo >> ver;
  std::string linha, host, token, origem; size_t tam = 0;
  std::getline(cab, linha);
  while (std::getline(cab, linha)) {
    auto p = linha.find(':'); if (p == std::string::npos) continue;
    std::string k = minusc(linha.substr(0, p)), v = linha.substr(p + 1);
    while (!v.empty() && (v[0] == ' ')) v.erase(0, 1); while (!v.empty() && (v.back() == '\r' || v.back() == ' ')) v.pop_back();
    if (k == "host") host = v; else if (k == "x-token") token = v; else if (k == "origin") origem = v; else if (k == "content-length") tam = (size_t)atol(v.c_str());
  }
  // Anti DNS-rebinding: só atende se o navegador estiver mesmo em 127.0.0.1/localhost desta porta.
  std::string p = ":" + std::to_string(g_porta);
  if (host != "127.0.0.1" + p && host != "localhost" + p) { responder(c, 403, "text/plain", "host recusado"); return; }
  if (!origem.empty() && origem != "http://127.0.0.1" + p && origem != "http://localhost" + p) { responder(c, 403, "text/plain", "origem recusada"); return; }
  if (tam > 16384) { responder(c, 400, "text/plain", "corpo grande demais"); return; }
  std::string corpo = req.substr(fim_cab + 4);
  while (corpo.size() < tam) { int n = recv(c, b, sizeof b, 0); if (n <= 0) return; corpo.append(b, n); }
  std::string caminho = alvo.substr(0, alvo.find('?'));

  if (metodo == "GET" && caminho == "/") {
    std::string h = PAGINA; auto troca = [&](const std::string& a, const std::string& n) { size_t i; while ((i = h.find(a)) != std::string::npos) h.replace(i, a.size(), n); };
    troca("__TAXA__", taxa_texto()); troca("__TOKEN__", g_token); troca("__VERSAO__", VERSAO); troca("__HW__", std::to_string(std::max(1u, std::thread::hardware_concurrency())));
    responder(c, 200, "text/html; charset=utf-8", h); return;
  }
  if (caminho.rfind("/api/", 0) != 0) { responder(c, 404, "text/plain", "não encontrado"); return; }
  if (token != g_token) { responder(c, 403, "application/json", R"({"erro":"token inválido"})"); return; }
  const std::string api = caminho.substr(5);
  if (metodo == "GET" && api == "estado") {
    json e = m.estado(); if (g_motor.ativo) { e["ativo"] = true; e["conectado"] = true; e["hashrate"] = g_motor.hashrate.load(); e["aceitas"] = g_motor.aceitas.load(); e["rejeitadas"] = g_motor.rejeitadas.load(); e["pool_status"] = "motor minotaurx"; e["pausa"] = g_motor.pausa(); e["temperatura"] = g_motor.temperatura.load(); e["bateria"] = g_motor.bateria.load(); } { std::lock_guard<std::mutex> l(g_log_mx); e["log"] = json(std::vector<std::string>(g_log.end() - std::min<size_t>(g_log.size(), 40), g_log.end())); }
    responder(c, 200, "application/json", e.dump()); return;
  }
  if (metodo == "GET" && api == "config") { responder(c, 200, "application/json", cfg_json(cfg).dump()); return; }
  if (metodo == "POST" && api == "iniciar") {
    json j; try { j = json::parse(corpo); } catch (...) { responder(c, 400, "application/json", R"({"erro":"JSON inválido"})"); return; }
    Config nova; std::string e = cfg_de_json(j, nova);
    if (e.empty()) { cfg = nova; std::ofstream(arq_config()) << cfg_json(cfg).dump(2); e = (cfg.algo == "minotaurx") ? g_motor.iniciar(cfg) : m.iniciar(cfg); }
    responder(c, 200, "application/json", json{{"erro", e}}.dump()); return;
  }
  if (metodo == "POST" && api == "parar") { m.parar(); g_motor.parar(); responder(c, 200, "application/json", "{}"); return; }
  if (metodo == "POST" && api == "autoteste") {
    if (m.ativo) { responder(c, 200, "application/json", R"({"erro":"pare a mineração antes do autoteste"})"); return; }
    std::string d; bool ok = autoteste(d); log(std::string("autoteste RandomX v1: ") + (ok ? "OK" : "FALHOU"));
    responder(c, 200, "application/json", json{{"ok", ok}, {"hash", d}}.dump()); return;
  }
  responder(c, 404, "application/json", R"({"erro":"rota desconhecida"})");
}

static void ao_sinal(int) { g_sair = true; }

#ifdef QMINER_LIB
int qminer_gui_main(int argc, char** argv) {  // versão biblioteca (APK): chamada pela thread JNI
#else
int main(int argc, char** argv) {
#endif
  bool abrir = true;
#ifdef QMINER_LIB
  g_sair = false;  // o serviço pode reiniciar o motor no mesmo processo
#endif
  for (int i = 1; i < argc; i++) {
    std::string a = argv[i];
    if (a == "--port" && i + 1 < argc) { int p = atoi(argv[++i]); if (p < 1024 || p > 65535) { fprintf(stderr, "ERRO: porta entre 1024 e 65535\n"); return 2; } g_porta = p; }
    else if (a == "--no-browser") abrir = false;
    else if (a == "--version") { printf("AlexeVS QuantumMiner GUI %s\n", VERSAO); return 0; }
    else if (a == "--selftest") { std::string d; bool ok = autoteste(d); printf("AUTOTESTE RandomX v1: %s (%s)\n", ok ? "OK" : "FALHOU", d.c_str()); return ok ? 0 : 1; }
    else { printf("Uso: qminer-gui [--port N] [--no-browser] [--selftest] [--version]\nAbre a interface em http://127.0.0.1:%u\n", g_porta); return a == "--help" ? 0 : 2; }
  }
#ifdef _WIN32
  WSADATA wd; WSAStartup(MAKEWORD(2, 2), &wd);
#else
  signal(SIGPIPE, SIG_IGN);
#endif
  std::signal(SIGINT, ao_sinal); std::signal(SIGTERM, ao_sinal);
  { std::random_device rd; uint8_t t[16]; for (auto& x : t) x = (uint8_t)rd(); g_token = hex(t, 16); }

  Config cfg; {
    std::ifstream f(arq_config());
    if (f) { try { json j = json::parse(f); Config c2; if (cfg_de_json(j, c2).empty()) cfg = c2; else { cfg.pool = j.value("pool", cfg.pool); cfg.carteira = j.value("carteira", std::string()); } } catch (...) {} }
    if (cfg.carteira.empty() && eh_android()) { cfg.max_temp = 40; cfg.dif_fixa = 2000; }  // celular: Mining Manager (40 °C) e share a cada ~2-3 min
  }

  sock_t srv = socket(AF_INET, SOCK_STREAM, 0);
  int um = 1; setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, (const char*)&um, sizeof um);
  sockaddr_in ad{}; ad.sin_family = AF_INET; ad.sin_port = htons((uint16_t)g_porta); ad.sin_addr.s_addr = htonl(INADDR_LOOPBACK);  // só 127.0.0.1
  if (bind(srv, (sockaddr*)&ad, sizeof ad) != 0 || listen(srv, 16) != 0) { fprintf(stderr, "ERRO: a porta %u está ocupada (use --port)\n", g_porta); return 3; }
#ifdef _WIN32
  DWORD to = 1000; setsockopt(srv, SOL_SOCKET, SO_RCVTIMEO, (const char*)&to, sizeof to);
#else
  struct timeval to{1, 0}; setsockopt(srv, SOL_SOCKET, SO_RCVTIMEO, &to, sizeof to);
#endif
  std::string url = "http://127.0.0.1:" + std::to_string(g_porta) + "/";
  printf("AlexeVS QuantumMiner GUI %s\nAbra no navegador: %s\n(Ctrl+C para sair)\n", VERSAO, url.c_str()); fflush(stdout);
  if (abrir) {
#ifdef _WIN32
    std::string cmd = "start \"\" \"" + url + "\""; system(cmd.c_str());
#else
    if (access("/data/data/com.termux/files/usr/bin/termux-open-url", X_OK) == 0) { std::string cmd = "/data/data/com.termux/files/usr/bin/termux-open-url " + url + " >/dev/null 2>&1 &"; if (system(cmd.c_str())) {} }
    else if (getenv("DISPLAY") || getenv("WAYLAND_DISPLAY")) { std::string cmd = "xdg-open " + url + " >/dev/null 2>&1 &"; if (system(cmd.c_str())) {} }
#endif
  }
  log("interface pronta em " + url);

  Minerador m;
  while (!g_sair) {
    // espera no máximo 1 s por conexão (select funciona igual no Windows e no Linux) e confere g_sair
    fd_set fs; FD_ZERO(&fs); FD_SET(srv, &fs); struct timeval tv{1, 0};
    if (select((int)srv + 1, &fs, nullptr, nullptr, &tv) <= 0) continue;
    sock_t c = accept(srv, nullptr, nullptr);
    if (c == INVALID_SOCKET) continue;
    atender(c, m, cfg);
    FECHAR(c);
  }
  log("saindo...");
  m.parar(); g_motor.parar();
  FECHAR(srv);
  return 0;
}
