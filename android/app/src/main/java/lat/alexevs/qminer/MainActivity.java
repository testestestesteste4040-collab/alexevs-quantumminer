package lat.alexevs.qminer;
import android.app.Activity;
import android.os.Bundle;
import android.webkit.WebView;
import android.webkit.WebViewClient;
import android.view.WindowManager;
public class MainActivity extends Activity {
  private WebView web;
  @Override protected void onCreate(Bundle b) {
    super.onCreate(b);
    getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
    Native.iniciar(getFilesDir().getAbsolutePath());   // só inicia o servidor; a mineração só começa quando você toca em "Iniciar"
    web = new WebView(this);
    web.getSettings().setJavaScriptEnabled(true);
    web.getSettings().setDomStorageEnabled(true);
    web.setWebViewClient(new WebViewClient());
    setContentView(web);
    new android.os.Handler().postDelayed(() -> web.loadUrl("http://127.0.0.1:8088/"), 600);
  }
  @Override public void onBackPressed() { moveTaskToBack(true); }
  @Override protected void onDestroy() { super.onDestroy(); if (isFinishing()) Native.parar(); }
}
