package lat.alexevs.qminer;
import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.Service;
import android.content.Intent;
import android.content.pm.ServiceInfo;
import android.os.Build;
import android.net.wifi.WifiManager;
import android.os.IBinder;
import android.os.PowerManager;
import org.json.JSONObject;
import java.io.BufferedReader;
import java.io.InputStreamReader;
import java.io.OutputStream;
import java.net.HttpURLConnection;
import java.net.URL;

/** Serviço em primeiro plano: mantém o motor vivo com o app fechado e fixa o status na notificação.
 *  Não inicia a mineração: ela só começa quando o usuário toca em "Iniciar" na interface. */
public class MinerService extends Service {
  static final String CANAL = "mineracao", ACAO_PARAR = "lat.alexevs.qminer.PARAR", ACAO_SAIR = "lat.alexevs.qminer.SAIR";
  static final int ID = 1; static final String BASE = "http://127.0.0.1:8088";
  /** Últimas linhas de erro do motor (stderr gravado em arquivo). Fica aqui, e não em Native, para funcionar mesmo se a .so não carregar. */
  static String lerLog(String home) {
    try { java.io.File f = new java.io.File(home, "qminer.log"); if (!f.exists()) return "";
      String t = new String(java.nio.file.Files.readAllBytes(f.toPath())); return t.length() > 1500 ? t.substring(t.length() - 1500) : t;
    } catch (Throwable e) { return ""; }
  }
  static volatile String erro = null;   // motivo da falha ao subir o motor (mostrado na tela)
  private PowerManager.WakeLock wake; private WifiManager.WifiLock wifi;
  private java.io.File marca; private boolean retomou, estavaAtivo;
  private volatile boolean rodando; private Thread poll; private volatile String token; private String ultimo = "";

  @Override public void onCreate() {
    super.onCreate();
    NotificationManager nm = getSystemService(NotificationManager.class);
    NotificationChannel c = new NotificationChannel(CANAL, "Status da mineração", NotificationManager.IMPORTANCE_LOW);
    c.setShowBadge(false); nm.createNotificationChannel(c);
    Notification n = montar(Status.de(null));
    // startForeground ANTES de qualquer coisa que possa falhar (senão o Android mata o app em 5 s)
    if (Build.VERSION.SDK_INT >= 34) startForeground(ID, n, ServiceInfo.FOREGROUND_SERVICE_TYPE_SPECIAL_USE); else startForeground(ID, n);
    try {
      PowerManager pm = getSystemService(PowerManager.class);
      wake = pm.newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "qminer:mineracao"); wake.setReferenceCounted(false); wake.acquire();
      WifiManager wm = (WifiManager) getApplicationContext().getSystemService(WIFI_SERVICE);
      if (wm != null) { wifi = wm.createWifiLock(WifiManager.WIFI_MODE_FULL_HIGH_PERF, "qminer:rede"); wifi.setReferenceCounted(false); wifi.acquire(); }
    } catch (Throwable t) { erro = "wakelock: " + t; }
    try { Native.iniciar(getFilesDir().getAbsolutePath()); }
    catch (Throwable t) { erro = "motor nativo: " + t + " (ABI do aparelho: " + String.join(",", Build.SUPPORTED_ABIS) + ")"; }
    marca = new java.io.File(getFilesDir(), "retomar");   // existe enquanto a mineração está ligada; se o Android matar o app, ela é retomada
    rodando = true;
    poll = new Thread(this::laco, "qminer-status"); poll.setDaemon(true); poll.start();
  }

  @Override public int onStartCommand(Intent i, int flags, int id) {
    String a = i == null ? null : i.getAction();
    if (ACAO_PARAR.equals(a)) new Thread(() -> http("POST", "/api/parar")).start();
    else if (ACAO_SAIR.equals(a)) { if (marca != null) marca.delete(); stopForeground(STOP_FOREGROUND_REMOVE); stopSelf(); }
    return START_STICKY;
  }

  @Override public void onDestroy() {
    rodando = false;
    try { Native.parar(); } catch (Throwable t) { }
    if (wake != null && wake.isHeld()) wake.release();
    if (wifi != null && wifi.isHeld()) wifi.release();
    super.onDestroy();
  }
  @Override public IBinder onBind(Intent i) { return null; }

  private void laco() {
    while (rodando) {
      JSONObject e = null;
      try { if (token == null) obterToken(); if (token != null) e = estado(); } catch (Exception ex) { e = null; }
      if (e != null) {
        boolean ativo = e.optBoolean("ativo");
        if (ativo) { estavaAtivo = true; try { marca.createNewFile(); } catch (Exception ex) { } }
        else if (estavaAtivo) { estavaAtivo = false; marca.delete(); }          // o usuário parou
        else if (!retomou && marca.exists()) { retomou = true; retomar(); }       // o app foi morto com a mineração ligada
      }
      Status s = Status.de(e);
      String chave = s.titulo + "|" + s.texto;
      if (!chave.equals(ultimo)) { ultimo = chave; getSystemService(NotificationManager.class).notify(ID, montar(s)); }
      try { Thread.sleep(2000); } catch (InterruptedException ie) { return; }
    }
  }
  private void retomar() {
    try {
      java.io.File cfg = new java.io.File(getFilesDir(), ".qminer-gui.json");
      if (!cfg.exists()) return;
      String corpo = new String(java.nio.file.Files.readAllBytes(cfg.toPath()), "UTF-8");
      http("POST", "/api/iniciar", corpo);
    } catch (Throwable t) { erro = "retomar: " + t; }
  }
  private void obterToken() { token = Status.tokenDe(http("GET", "/")); }
  private JSONObject estado() throws Exception { String r = http("GET", "/api/estado"); if (r == null) { token = null; return null; } return new JSONObject(r); }

  private String http(String metodo, String caminho) { return http(metodo, caminho, "{}"); }
  private String http(String metodo, String caminho, String corpo) {
    try {
      HttpURLConnection c = (HttpURLConnection) new URL(BASE + caminho).openConnection();
      c.setRequestMethod(metodo); c.setConnectTimeout(1500); c.setReadTimeout(3000);
      if (token != null && caminho.startsWith("/api/")) { c.setRequestProperty("X-Token", token); c.setRequestProperty("Origin", BASE); }
      if ("POST".equals(metodo)) { c.setDoOutput(true); c.setRequestProperty("Content-Type", "application/json"); try (OutputStream o = c.getOutputStream()) { o.write(corpo.getBytes("UTF-8")); } }
      if (c.getResponseCode() != 200) return null;
      try (BufferedReader r = new BufferedReader(new InputStreamReader(c.getInputStream()))) { StringBuilder b = new StringBuilder(); String l; while ((l = r.readLine()) != null) b.append(l).append('\n'); return b.toString(); }
    } catch (Exception e) { return null; }
  }

  private Notification montar(Status s) {
    PendingIntent abrir = PendingIntent.getActivity(this, 0, new Intent(this, MainActivity.class).addFlags(Intent.FLAG_ACTIVITY_SINGLE_TOP), PendingIntent.FLAG_IMMUTABLE | PendingIntent.FLAG_UPDATE_CURRENT);
    Notification.Builder b = new Notification.Builder(this, CANAL).setSmallIcon(R.drawable.ic_stat_miner).setContentTitle(s.titulo).setContentText(s.texto)
      .setStyle(new Notification.BigTextStyle().bigText(s.texto)).setOngoing(true).setOnlyAlertOnce(true).setShowWhen(false).setCategory(Notification.CATEGORY_SERVICE).setContentIntent(abrir);
    if (s.ativo) b.addAction(new Notification.Action.Builder(null, "Parar", servico(ACAO_PARAR, 1)).build());
    b.addAction(new Notification.Action.Builder(null, "Sair", servico(ACAO_SAIR, 2)).build());
    return b.build();
  }
  private PendingIntent servico(String acao, int cod) { return PendingIntent.getService(this, cod, new Intent(this, MinerService.class).setAction(acao), PendingIntent.FLAG_IMMUTABLE | PendingIntent.FLAG_UPDATE_CURRENT); }
}
