// Ponte JNI: roda o servidor web local do QuantumMiner numa thread e deixa o WebView abrir http://127.0.0.1:8088
#include <jni.h>
#include <cstdlib>
#include <string>
#include <thread>
int qminer_gui_main(int argc, char** argv);
void qminer_gui_sair();
static std::thread* g_th = nullptr;
extern "C" JNIEXPORT void JNICALL Java_lat_alexevs_qminer_Native_iniciar(JNIEnv* env, jclass, jstring home) {
  if (g_th) return;
  const char* h = env->GetStringUTFChars(home, nullptr);
  setenv("HOME", h, 1); setenv("ANDROID_ROOT", "/system", 0);
  env->ReleaseStringUTFChars(home, h);
  g_th = new std::thread([] { static char a0[] = "qminer-gui", a1[] = "--no-browser", a2[] = "--port", a3[] = "8088"; char* av[] = {a0, a1, a2, a3, nullptr}; qminer_gui_main(4, av); });
}
extern "C" JNIEXPORT void JNICALL Java_lat_alexevs_qminer_Native_parar(JNIEnv*, jclass) {
  if (!g_th) return; qminer_gui_sair(); g_th->join(); delete g_th; g_th = nullptr;
}
