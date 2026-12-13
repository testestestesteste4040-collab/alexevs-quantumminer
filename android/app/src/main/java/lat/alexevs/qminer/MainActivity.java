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
import android.webkit.WebResourceError;
import android.webkit.WebResourceRequest;
import android.webkit.WebView;
import android.webkit.WebViewClient;
public class MainActivity extends Activity {
  private WebView web; private final Handler h = new Handler(Looper.getMainLooper()); private int tentativas = 0;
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
        if (tentativas++ < 15) h.postDelayed(() -> web.loadUrl("http://127.0.0.1:8088/"), 700); else mostrarErro();
      }
    });
    setContentView(web);
    pedirSemOtimizacaoDeBateria();
    h.postDelayed(() -> web.loadUrl("http://127.0.0.1:8088/"), 600);
  }
  /** Sem isso o Android (Xiaomi/Samsung/etc.) congela o serviço com a tela apagada. */
  private void pedirSemOtimizacaoDeBateria() {
    try {
      PowerManager pm = getSystemService(PowerManager.class);
      if (!pm.isIgnoringBatteryOptimizations(getPackageName()))
        startActivity(new Intent(Settings.ACTION_REQUEST_IGNORE_BATTERY_OPTIMIZATIONS, Uri.parse("package:" + getPackageName())));
    } catch (Throwable t) { }
  }
  private void mostrarErro() {
    TextView t = new TextView(this); t.setTextIsSelectable(true); t.setTextSize(14); t.setPadding(32, 48, 32, 32);
    t.setText("O motor do QuantumMiner não subiu em 127.0.0.1:8088.\n\nMotivo: " + (MinerService.erro != null ? MinerService.erro : "desconhecido")
      + "\n\nLog do motor:\n" + MinerService.lerLog(getFilesDir().getAbsolutePath()) + "\n\nFeche o app e abra de novo. Se persistir, envie esta tela.");
    setContentView(t);
  }
  @Override public void onBackPressed() { moveTaskToBack(true); }   // minimiza; o serviço e a notificação continuam
}
