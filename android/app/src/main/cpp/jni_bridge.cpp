// Ponte JNI: roda o servidor web local do QuantumMiner numa thread e deixa o WebView abrir http://127.0.0.1:8088
#include <jni.h>
#include <cstdlib>
#include <string>
#include <thread>
#include <cstdio>
#include <android/log.h>
#include <signal.h>
#include <unwind.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/prctl.h>
#include <sys/syscall.h>

// Grava a pilha do crash nativo (biblioteca+offset) em files/crash-nativo.txt e devolve o sinal ao sistema.
static char g_crash_path[600];
static struct sigaction g_antigo[32];
static volatile sig_atomic_t g_dentro = 0;
struct BT { int fd, n; };
static _Unwind_Reason_Code bt_cb(struct _Unwind_Context* c, void* a) {
  BT* b = (BT*)a; uintptr_t pc = _Unwind_GetIP(c); if (!pc) return _URC_END_OF_STACK;
  Dl_info i; char buf[420]; int n;
  if (dladdr((void*)pc, &i) && i.dli_fname) n = snprintf(buf, sizeof buf, "#%02d %s+0x%lx (%s)\n", b->n, i.dli_fname, (unsigned long)(pc - (uintptr_t)i.dli_fbase), i.dli_sname ? i.dli_sname : "?");
  else n = snprintf(buf, sizeof buf, "#%02d pc %p\n", b->n, (void*)pc);
  if (write(b->fd, buf, n) < 0) {}
  return ++b->n > 45 ? _URC_END_OF_STACK : _URC_NO_REASON;
}
static void ao_crash(int sig, siginfo_t* si, void*) {
  if (!g_dentro) {
    g_dentro = 1;
    int fd = open(g_crash_path, O_WRONLY | O_CREAT | O_APPEND, 0600);
    if (fd >= 0) {
      char nome[32] = {0}; prctl(PR_GET_NAME, nome); char h[320];
      int n = snprintf(h, sizeof h, "SINAL %d codigo %d endereco %p thread '%s' tid %ld\n", sig, si->si_code, si->si_addr, nome, (long)syscall(SYS_gettid));
      if (write(fd, h, n) < 0) {}
      BT b{fd, 0}; _Unwind_Backtrace(bt_cb, &b); close(fd);
    }
  }
  sigaction(sig, &g_antigo[sig], nullptr);   // o resto (tombstone) fica com o sistema
}
static void instalar_crash(const char* home) {
  snprintf(g_crash_path, sizeof g_crash_path, "%s/crash-nativo.txt", home);
  struct sigaction sa{}; sa.sa_sigaction = ao_crash; sa.sa_flags = SA_SIGINFO | SA_ONSTACK; sigemptyset(&sa.sa_mask);
  for (int sg : {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT}) sigaction(sg, &sa, &g_antigo[sg]);
}
int qminer_gui_main(int argc, char** argv);
void qminer_gui_sair();
static std::thread* g_th = nullptr;
extern "C" JNIEXPORT void JNICALL Java_lat_alexevs_qminer_Native_iniciar(JNIEnv* env, jclass, jstring home) {
  if (g_th) return;
  const char* h = env->GetStringUTFChars(home, nullptr);
  setenv("HOME", h, 1); setenv("ANDROID_ROOT", "/system", 0);
  instalar_crash(h);
  std::string log = std::string(h) + "/qminer.log";
  env->ReleaseStringUTFChars(home, h);
  freopen(log.c_str(), "w", stderr);
  g_th = new std::thread([] { static char a0[] = "qminer-gui", a1[] = "--no-browser", a2[] = "--port", a3[] = "8088"; char* av[] = {a0, a1, a2, a3, nullptr}; try { int rc = qminer_gui_main(4, av); __android_log_print(ANDROID_LOG_INFO, "qminer", "qminer_gui_main terminou rc=%d", rc); fprintf(stderr, "motor terminou rc=%d\n", rc); fflush(stderr); }
    catch (const std::exception& e) { __android_log_print(ANDROID_LOG_ERROR, "qminer", "excecao: %s", e.what()); fprintf(stderr, "excecao: %s\n", e.what()); fflush(stderr); }
    catch (...) { fprintf(stderr, "excecao desconhecida\n"); fflush(stderr); } });
}
extern "C" JNIEXPORT void JNICALL Java_lat_alexevs_qminer_Native_parar(JNIEnv*, jclass) {
  if (!g_th) return; qminer_gui_sair(); g_th->join(); delete g_th; g_th = nullptr;
}
