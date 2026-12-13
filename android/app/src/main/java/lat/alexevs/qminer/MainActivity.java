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
import android.app.AlertDialog;
import android.content.ComponentName;
import android.webkit.WebResourceError;
import android.webkit.WebResourceRequest;
import android.webkit.WebView;
import android.webkit.WebViewClient;
public class MainActivity extends Activity {
  private WebView web; private final Handler h = new Handler(Looper.getMainLooper()); private int tentativas = 0; private boolean falhou, erroMostrado, avisou;
  @Override protected void onCreate(Bundle b) {
    super.onCreate(b);
    getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
    if (Build.VERSION.SDK_INT >= 33 && checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED)
      requestPermissions(new String[]{Manifest.permission.POST_NOTIFICATIONS}, 1);   // para ver o status na notificação
    startForegroundService(new Intent(this, MinerService.class));   // sobe o servidor local; NÃO inicia a mineração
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
  }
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
  private void mostrarErro() {
    TextView t = new TextView(this); t.setTextIsSelectable(true); t.setTextSize(14); t.setPadding(32, 48, 32, 32);
    t.setText("O motor do QuantumMiner não subiu em 127.0.0.1:8088.\n\nMotivo: " + (MinerService.erro != null ? MinerService.erro : "desconhecido")
      + "\n\nLog do motor:\n" + MinerService.lerLog(getFilesDir().getAbsolutePath()) + "\n\nFeche o app e abra de novo. Se persistir, envie esta tela.");
    setContentView(t);
  }
  @Override public void onBackPressed() { moveTaskToBack(true); }   // minimiza; o serviço e a notificação continuam
}
