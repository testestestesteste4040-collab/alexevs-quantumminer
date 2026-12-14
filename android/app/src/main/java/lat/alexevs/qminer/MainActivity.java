package lat.alexevs.qminer;
import android.Manifest;
import android.app.Activity;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.net.Uri;
import android.os.PowerManager;
import android.provider.Settings;
import android.view.WindowManager;
import android.widget.TextView;
import android.app.ActivityManager;
import android.app.ApplicationExitInfo;
import android.app.AlertDialog;
import android.content.SharedPreferences;
import android.widget.Toast;
import android.content.ComponentName;
import android.webkit.WebResourceError;
import android.webkit.WebResourceRequest;
import android.webkit.WebView;
import android.webkit.WebViewClient;
public class MainActivity extends Activity {
  private WebView web; private final Handler h = new Handler(Looper.getMainLooper()); private int tentativas = 0; private boolean falhou, erroMostrado, avisou;
  @Override protected void onCreate(Bundle b) {
    super.onCreate(b);
    final java.io.File crash = new java.io.File(getFilesDir(), "crash.txt");
    final Thread.UncaughtExceptionHandler antigo = Thread.getDefaultUncaughtExceptionHandler();
    Thread.setDefaultUncaughtExceptionHandler((th, ex) -> {   // guarda o motivo do fechamento para mostrar na próxima abertura
      try { java.io.StringWriter w = new java.io.StringWriter(); ex.printStackTrace(new java.io.PrintWriter(w)); java.nio.file.Files.write(crash.toPath(), ("[" + th.getName() + "] " + w).getBytes()); } catch (Throwable t) { }
      if (antigo != null) antigo.uncaughtException(th, ex);
    });
    getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
    if (Build.VERSION.SDK_INT >= 33 && checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED)
      requestPermissions(new String[]{Manifest.permission.POST_NOTIFICATIONS}, 1);   // para ver o status na notificação
    try { startForegroundService(new Intent(this, MinerService.class)); } catch (Throwable t) { MinerService.erro = "iniciar serviço: " + t; }   // sobe o servidor local; NÃO inicia a mineração
    web = new WebView(this);
    web.getSettings().setJavaScriptEnabled(true); web.getSettings().setDomStorageEnabled(true);
    web.setWebViewClient(new WebViewClient() {
      @Override public void onReceivedError(WebView v, WebResourceRequest r, WebResourceError e) {   // servidor ainda subindo: tenta de novo
        if (!r.isForMainFrame()) return;
        falhou = true;
        if (tentativas++ < 15) h.postDelayed(() -> web.loadUrl("http://127.0.0.1:8088/"), 700);
        else { if (!erroMostrado) { erroMostrado = true; mostrarErro(); } }
      }
    });
    setContentView(web);
    web.getSettings().setCacheMode(android.webkit.WebSettings.LOAD_NO_CACHE);
    h.postDelayed(() -> web.loadUrl("http://127.0.0.1:8088/"), 600);
    h.postDelayed(this::mostrarFechamentoAnterior, 1200);
    tratarIntent(getIntent());
  }
  @Override protected void onNewIntent(Intent i) { super.onNewIntent(i); setIntent(i); tratarIntent(i); }
  /** A conexão com 127.0.0.1 cai quando o Android congela/mata o serviço: ao voltar para o app, sobe o serviço de novo e recarrega a página. */
  @Override protected void onResume() {
    super.onResume();
    if (!erroMostrado) {
      startForegroundService(new Intent(this, MinerService.class));
      if (falhou || web.getUrl() == null) { tentativas = 0; falhou = false; h.postDelayed(() -> web.loadUrl("http://127.0.0.1:8088/"), 800); }
    }
    if (!avisou) { avisou = true; h.postDelayed(this::avisarBateria, 1500); }
  }
  private static final String[][] AUTOSTART = {
    {"com.miui.securitycenter", "com.miui.permcenter.autostart.AutoStartManagementActivity"},
    {"com.huawei.systemmanager", "com.huawei.systemmanager.startupmgr.ui.StartupNormalAppListActivity"},
    {"com.coloros.safecenter", "com.coloros.safecenter.permission.startup.StartupAppListActivity"},
    {"com.oppo.safe", "com.oppo.safe.permission.startup.StartupAppListActivity"},
    {"com.vivo.permissionmanager", "com.vivo.permissionmanager.activity.BgStartUpManagerActivity"},
    {"com.samsung.android.lool", "com.samsung.android.sm.ui.battery.BatteryActivity"},
    {"com.asus.mobilemanager", "com.asus.mobilemanager.autostart.AutoStartActivity"},
    {"com.letv.android.letvsafe", "com.letv.android.letvsafe.AutobootManageActivity"}};
  private void abrir(Intent i) { try { startActivity(i); } catch (Throwable t) { } }
  private void abrirAutostartDoFabricante() {
    for (String[] c : AUTOSTART) { try { startActivity(new Intent().setComponent(new ComponentName(c[0], c[1]))); return; } catch (Throwable t) { } }
    abrir(new Intent(Settings.ACTION_APPLICATION_DETAILS_SETTINGS, Uri.parse("package:" + getPackageName())));
  }
  /** Pede ao usuário para tirar as travas de bateria que fazem o Android matar a mineração. */
  private void avisarBateria() {
    PowerManager pm = getSystemService(PowerManager.class);
    boolean livre = pm.isIgnoringBatteryOptimizations(getPackageName()), economia = pm.isPowerSaveMode();
    if (livre && !economia) return;
    StringBuilder m = new StringBuilder();
    if (!livre) m.append("• O app está sujeito à otimização de bateria: o Android pode congelá-lo com a tela apagada.\n");
    if (economia) m.append("• O Modo de economia de bateria está ligado: ele limita o processamento em segundo plano. Desligue-o.\n");
    m.append("\nToque em \"Liberar\" e escolha Permitir. Em Xiaomi/Samsung/Oppo/Vivo, use também \"Início automático\" e marque Sem restrições.");
    new AlertDialog.Builder(this).setTitle("Tirar as travas de bateria").setMessage(m.toString())
      .setPositiveButton("Liberar", (d, w) -> {
        if (!livre) abrir(new Intent(Settings.ACTION_REQUEST_IGNORE_BATTERY_OPTIMIZATIONS, Uri.parse("package:" + getPackageName())));
        else abrir(new Intent(Settings.ACTION_BATTERY_SAVER_SETTINGS)); })
      .setNeutralButton("Início automático", (d, w) -> abrirAutostartDoFabricante())
      .setNegativeButton("Agora não", null).show();
  }

  /** Toque na notificação: abre o monitor flutuante (precisa da permissão "Sobrepor a outros apps"). */
  private void tratarIntent(Intent i) {
    if (i == null || !i.getBooleanExtra("monitor", false)) return;
    i.removeExtra("monitor");
    if (Settings.canDrawOverlays(this)) {
      startService(new Intent(this, MinerService.class).setAction(MinerService.ACAO_MONITOR));
      moveTaskToBack(true);
    } else {
      Toast.makeText(this, "Permita \"Sobrepor a outros apps\" para o QuantumMiner e toque na notificação de novo.", Toast.LENGTH_LONG).show();
      abrir(new Intent(Settings.ACTION_MANAGE_OVERLAY_PERMISSION, Uri.parse("package:" + getPackageName())));
    }
  }
  /** Por que o processo anterior morreu (crash Java, crash nativo, falta de memória, economia de bateria...). */
  private String fechamentoAnterior(boolean marcarVisto) {
    StringBuilder r = new StringBuilder();
    try { java.io.File c = new java.io.File(getFilesDir(), "crash.txt");
      if (c.exists()) { String t = new String(java.nio.file.Files.readAllBytes(c.toPath())); r.append("Crash Java:\n").append(t.length() > 1200 ? t.substring(0, 1200) : t).append('\n'); if (marcarVisto) c.delete(); }
    } catch (Throwable t) { }
    try { java.io.File c = new java.io.File(getFilesDir(), "crash-nativo.txt");
      if (c.exists()) { String t = new String(java.nio.file.Files.readAllBytes(c.toPath())); r.append("Pilha do crash nativo (fim do arquivo):\n").append(t.length() > 3500 ? t.substring(t.length() - 3500) : t).append('\n'); if (marcarVisto) c.delete(); }
    } catch (Throwable t) { }
    String lg = MinerService.lerLog(getFilesDir().getAbsolutePath());
    if (!lg.isEmpty()) r.append("Fim do log do motor (último passo antes do crash):\n").append(lg.length() > 1200 ? lg.substring(lg.length() - 1200) : lg).append('\n');
    if (Build.VERSION.SDK_INT >= 30) try {
      SharedPreferences sp = getSharedPreferences("diag", MODE_PRIVATE); long visto = sp.getLong("visto", 0), maior = visto;
      for (ApplicationExitInfo e : getSystemService(ActivityManager.class).getHistoricalProcessExitReasons(null, 0, 6)) {
        if (e.getTimestamp() <= visto) continue; maior = Math.max(maior, e.getTimestamp());
        int rz = e.getReason(); if (rz == ApplicationExitInfo.REASON_USER_REQUESTED || rz == ApplicationExitInfo.REASON_EXIT_SELF && e.getStatus() == 0) continue;
        r.append("Processo morto: ").append(nomeMotivo(rz)).append(" · status ").append(e.getStatus()).append(" · rss ").append(e.getRss() / 1024).append(" MB\n");
        if (e.getDescription() != null) r.append("  ").append(e.getDescription()).append('\n');
        try (java.io.InputStream in = e.getTraceInputStream()) {   // tombstone dos crashes nativos
          if (in != null) { java.io.ByteArrayOutputStream bo = new java.io.ByteArrayOutputStream(); byte[] buf = new byte[8192]; int n; while ((n = in.read(buf)) > 0 && bo.size() < 600000) bo.write(buf, 0, n);
            r.append(Tomb.relatorio(bo.toByteArray())); }
        } catch (Throwable t) { r.append("(sem tombstone: ").append(t).append(")\n"); }
      }
      if (marcarVisto) sp.edit().putLong("visto", maior).apply();
    } catch (Throwable t) { r.append("(sem histórico: ").append(t).append(")\n"); }
    return r.toString();
  }
  private static String nomeMotivo(int r) {
    switch (r) { case ApplicationExitInfo.REASON_CRASH: return "crash Java"; case ApplicationExitInfo.REASON_CRASH_NATIVE: return "crash nativo (.so)";
      case ApplicationExitInfo.REASON_LOW_MEMORY: return "falta de memória"; case ApplicationExitInfo.REASON_SIGNALED: return "morto por sinal (economia de bateria/fabricante)";
      case ApplicationExitInfo.REASON_EXCESSIVE_RESOURCE_USAGE: return "uso excessivo de recursos"; case ApplicationExitInfo.REASON_ANR: return "ANR";
      case ApplicationExitInfo.REASON_INITIALIZATION_FAILURE: return "falha ao iniciar"; case ApplicationExitInfo.REASON_PERMISSION_CHANGE: return "mudança de permissão";
      case ApplicationExitInfo.REASON_DEPENDENCY_DIED: return "dependência morreu"; case ApplicationExitInfo.REASON_OTHER: return "outro (provável gerenciador do fabricante)";
      default: return "código " + r; }
  }
  private void mostrarFechamentoAnterior() {
    String d = fechamentoAnterior(true); if (d.isEmpty()) return;
    final String completo = d;
    TextView t = new TextView(this); t.setTextIsSelectable(true); t.setTextSize(11); t.setTypeface(android.graphics.Typeface.MONOSPACE); t.setPadding(40, 24, 40, 0); t.setText(d);
    android.widget.ScrollView sv = new android.widget.ScrollView(this); sv.addView(t);
    new AlertDialog.Builder(this).setTitle("O app foi fechado antes. Motivo:").setView(sv).setPositiveButton("OK", null)
      .setNeutralButton("Copiar tudo", (x, w) -> { getSystemService(android.content.ClipboardManager.class).setPrimaryClip(android.content.ClipData.newPlainText("qminer", completo)); Toast.makeText(this, "Copiado. Cole no chat.", Toast.LENGTH_LONG).show(); }).show();
  }
  private void mostrarErro() {
    TextView t = new TextView(this); t.setTextIsSelectable(true); t.setTextSize(14); t.setPadding(32, 48, 32, 32);
    t.setText("O motor do QuantumMiner não subiu em 127.0.0.1:8088.\n\nMotivo: " + (MinerService.erro != null ? MinerService.erro : "desconhecido")
      + "\n\nFechamento anterior:\n" + fechamentoAnterior(false) + "\n\nLog do motor:\n" + MinerService.lerLog(getFilesDir().getAbsolutePath()) + "\n\nFeche o app e abra de novo. Se persistir, envie esta tela.");
    setContentView(t);
  }
  @Override public void onBackPressed() { moveTaskToBack(true); }   // minimiza; o serviço e a notificação continuam
}
