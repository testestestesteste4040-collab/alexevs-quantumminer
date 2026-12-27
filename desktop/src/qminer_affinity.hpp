// Afinidade de CPU (pinning) opcional do QuantumMiner — sem dependências além da stdlib.
// Uso: lista "6,7,0,1,2,3" = thread i roda no núcleo lista[i % tamanho]. Lista vazia = sem pinning
// (comportamento original). Num aparelho big.LITTLE (ex.: Moto G54: cpu6,7 = Cortex-A78,
// cpu0-5 = Cortex-A55), pôr os núcleos grandes primeiro dá as primeiras threads aos núcleos rápidos
// e evita migração entre clusters (que joga fora cache L1/L2 e o scratchpad quente).
// Falha ao fixar (núcleo inexistente, cpuset do Android) NÃO aborta: devolve false e quem chama avisa.
#pragma once
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
#ifdef _WIN32
#include <windows.h>
#elif defined(__ANDROID__)
#include <sys/syscall.h>
#include <unistd.h>
#else
#include <sched.h>
#include <unistd.h>
#endif

namespace qminer {

// "6,7,0,1" -> {6,7,0,1}; "" -> {} (sem pinning). false se houver lixo (letra, negativo, vazio entre vírgulas).
inline bool parse_pin(const std::string& s, std::vector<unsigned>& out) {
  out.clear();
  if (s.empty()) return true;
  size_t i = 0;
  while (i < s.size()) {
    if (s[i] < '0' || s[i] > '9') return false;
    unsigned long v = 0;
    while (i < s.size() && s[i] >= '0' && s[i] <= '9') { v = v * 10 + (unsigned)(s[i] - '0'); if (v > 4095) return false; i++; }
    out.push_back((unsigned)v);
    if (i < s.size()) { if (s[i] != ',') return false; i++; if (i >= s.size()) return false; }
  }
  return !out.empty();
}

// Fixa a thread ATUAL no núcleo dado. true se o SO aceitou.
inline bool pin_atual(unsigned cpu) {
#ifdef _WIN32
  if (cpu >= 64) return false;
  return SetThreadAffinityMask(GetCurrentThread(), (DWORD_PTR)1ull << cpu) != 0;
#elif defined(__ANDROID__)
  // Via syscall: nao depende de cpu_set_t/sched_setaffinity expostos pelo bionic/NDK da versao.
  if (cpu >= 64) return false;
  uint64_t mask = 1ull << cpu;
  return syscall(SYS_sched_setaffinity, 0, sizeof mask, &mask) == 0;
#else
  cpu_set_t set; CPU_ZERO(&set); CPU_SET(cpu, &set);
  return sched_setaffinity(0, sizeof set, &set) == 0;
#endif
}

// Núcleo da thread idx segundo a lista (cicla se houver mais threads que núcleos listados).
inline unsigned pin_cpu(const std::vector<unsigned>& pin, unsigned idx) { return pin[idx % pin.size()]; }

// Máscara hexadecimal p/ ferramentas que pedem máscara (ex.: cpuminer-opt --cpu-affinity).
// Só p/ núcleos < 64; devolve "" se algum núcleo não couber na máscara.
inline std::string pin_mascara_hex(const std::vector<unsigned>& pin) {
  uint64_t m = 0;
  for (unsigned c : pin) { if (c >= 64) return ""; m |= 1ull << c; }
  char b[32]; snprintf(b, sizeof b, "0x%llx", (unsigned long long)m);
  return b;
}

}  // namespace qminer
