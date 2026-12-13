package lat.alexevs.qminer;
import android.Manifest;
import android.app.Activity;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.view.WindowManager;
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
        if (r.isForMainFrame() && tentativas++ < 15) h.postDelayed(() -> web.loadUrl("http://127.0.0.1:8088/"), 700);
      }
    });
    setContentView(web);
    h.postDelayed(() -> web.loadUrl("http://127.0.0.1:8088/"), 600);
  }
  @Override public void onBackPressed() { moveTaskToBack(true); }   // minimiza; o serviço e a notificação continuam
}
