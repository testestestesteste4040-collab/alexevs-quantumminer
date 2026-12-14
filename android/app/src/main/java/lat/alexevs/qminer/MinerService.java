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
import android.os.Handler;
import android.content.IntentFilter;
import android.os.BatteryManager;
import android.os.IBinder;
import android.os.Looper;
import android.provider.Settings;
import android.view.Gravity;
import android.view.MotionEvent;
import android.view.View;
import android.view.WindowManager;
import android.graphics.Color;
import android.graphics.PixelFormat;
import android.graphics.drawable.GradientDrawable;
import android.widget.LinearLayout;
import android.widget.TextView;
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
  static final String CANAL = "mineracao", ACAO_PARAR = "lat.alexevs.qminer.PARAR", ACAO_SAIR = "lat.alexevs.qminer.SAIR", ACAO_MONITOR = "lat.alexevs.qminer.MONITOR";
  static final int ID = 1; static final String BASE = "http://127.0.0.1:8088";
  /** Últimas linhas de erro do motor (stderr gravado em arquivo). Fica aqui, e não em Native, para funcionar mesmo se a .so não carregar. */
  static String lerLog(String home) {
    try { java.io.File f = new java.io.File(home, "qminer.log"); if (!f.exists()) return "";
      String t = new String(java.nio.file.Files.readAllBytes(f.toPath())); return t.length() > 1500 ? t.substring(t.length() - 1500) : t;
    } catch (Throwable e) { return ""; }
  }
  static volatile String erro = null;   // motivo da falha ao subir o motor (mostrado na tela)
  private PowerManager.WakeLock wake; private WifiManager.WifiLock wifi;
  private final Handler ui = new Handler(Looper.getMainLooper());
  private View painel; private TextView tvHs, tvShares, tvInfo; private WindowManager.LayoutParams lp; private volatile JSONObject ultimoJson;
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
    telemetria();   // temperatura e carga da bateria, para o controle de temperatura/bateria (RandomX e MinotaurX)
    try { android.system.Os.setenv("QMINER_MOTOR", getApplicationInfo().nativeLibraryDir + "/libcpuminer.so", true); } catch (Throwable t) { erro = "motor minotaurx: " + t; }
    try { Native.iniciar(getFilesDir().getAbsolutePath()); }
    catch (Throwable t) { erro = "motor nativo: " + t + " (ABI do aparelho: " + String.join(",", Build.SUPPORTED_ABIS) + ")"; }
    marca = new java.io.File(getFilesDir(), "retomar");   // existe enquanto a mineração está ligada; se o Android matar o app, ela é retomada
    rodando = true;
    poll = new Thread(this::laco, "qminer-status"); poll.setDaemon(true); poll.start();
  }

  @Override public int onStartCommand(Intent i, int flags, int id) {
    String a = i == null ? null : i.getAction();
    if (ACAO_PARAR.equals(a)) new Thread(() -> http("POST", "/api/parar")).start();
    else if (ACAO_MONITOR.equals(a)) ui.post(this::alternarMonitor);
    else if (ACAO_SAIR.equals(a)) { ui.post(this::fecharMonitor); if (marca != null) marca.delete(); stopForeground(STOP_FOREGROUND_REMOVE); stopSelf(); }
    return START_STICKY;
  }

  @Override public void onDestroy() {
    rodando = false; fecharMonitor();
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
      telemetria(); ultimoJson = e; ui.post(this::atualizarMonitor);
      Status s = Status.de(e);
      String chave = s.titulo + "|" + s.texto;
      if (!chave.equals(ultimo)) { ultimo = chave; getSystemService(NotificationManager.class).notify(ID, montar(s)); }
      try { Thread.sleep(2000); } catch (InterruptedException ie) { return; }
    }
  }
  /** O Android não deixa o app ler /sys/class/thermal; a temperatura da bateria e a carga vêm do BatteryManager. */
  private void telemetria() {
    try {
      Intent b = registerReceiver(null, new IntentFilter(Intent.ACTION_BATTERY_CHANGED)); if (b == null) return;
      int t = b.getIntExtra(BatteryManager.EXTRA_TEMPERATURE, -1), l = b.getIntExtra(BatteryManager.EXTRA_LEVEL, -1), sc = b.getIntExtra(BatteryManager.EXTRA_SCALE, 100);
      Native.telemetria(t > 0 ? t / 10.0 : -1, l >= 0 && sc > 0 ? l * 100.0 / sc : -1);
    } catch (Throwable x) { }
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

  // ---------- monitor flutuante (velocidade e shares) ----------
  private void alternarMonitor() { if (painel != null) fecharMonitor(); else abrirMonitor(); }
  private void abrirMonitor() {
    if (painel != null || !Settings.canDrawOverlays(this)) return;
    try {
      float d = getResources().getDisplayMetrics().density;
      LinearLayout box = new LinearLayout(this); box.setOrientation(LinearLayout.VERTICAL);
      int p = (int) (10 * d); box.setPadding(p, p, p, p);
      GradientDrawable bg = new GradientDrawable(); bg.setColor(0xE6101820); bg.setCornerRadius(12 * d); bg.setStroke((int) d, 0xFF2EC4B6); box.setBackground(bg);
      LinearLayout topo = new LinearLayout(this); topo.setOrientation(LinearLayout.HORIZONTAL);
      TextView t = txt("QuantumMiner", 11, 0xFF2EC4B6); t.setLayoutParams(new LinearLayout.LayoutParams(0, -2, 1f));
      TextView x = txt("✕", 14, 0xFFFFFFFF); x.setPadding((int) (12 * d), 0, 0, 0); x.setOnClickListener(v -> fecharMonitor());
      TextView ap = txt("⤢", 14, 0xFFFFFFFF); ap.setPadding((int) (12 * d), 0, 0, 0);
      ap.setOnClickListener(v -> startActivity(new Intent(this, MainActivity.class).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_SINGLE_TOP)));
      topo.addView(t); topo.addView(ap); topo.addView(x);
      tvHs = txt("— H/s", 22, 0xFFFFFFFF); tvShares = txt("aceitas 0 · rejeitadas 0", 12, 0xFFDDDDDD); tvInfo = txt("", 11, 0xFF9AA5B1);
      box.addView(topo); box.addView(tvHs); box.addView(tvShares); box.addView(tvInfo);
      lp = new WindowManager.LayoutParams(-2, -2, WindowManager.LayoutParams.TYPE_APPLICATION_OVERLAY,
        WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE | WindowManager.LayoutParams.FLAG_LAYOUT_NO_LIMITS, PixelFormat.TRANSLUCENT);
      lp.gravity = Gravity.TOP | Gravity.START; lp.x = (int) (12 * d); lp.y = (int) (120 * d);
      box.setOnTouchListener(new View.OnTouchListener() {   // arrastar
        int x0, y0; float tx, ty;
        @Override public boolean onTouch(View v, MotionEvent e) {
          switch (e.getAction()) {
            case MotionEvent.ACTION_DOWN: x0 = lp.x; y0 = lp.y; tx = e.getRawX(); ty = e.getRawY(); return true;
            case MotionEvent.ACTION_MOVE: lp.x = x0 + (int) (e.getRawX() - tx); lp.y = y0 + (int) (e.getRawY() - ty);
              try { getSystemService(WindowManager.class).updateViewLayout(v, lp); } catch (Throwable ex) { } return true;
          }
          return false;
        }
      });
      getSystemService(WindowManager.class).addView(box, lp); painel = box; atualizarMonitor();
    } catch (Throwable t) { erro = "monitor: " + t; painel = null; }
  }
  private TextView txt(String s, int sp, int cor) { TextView t = new TextView(this); t.setText(s); t.setTextSize(sp); t.setTextColor(cor); return t; }
  private void fecharMonitor() {
    if (painel == null) return;
    try { getSystemService(WindowManager.class).removeView(painel); } catch (Throwable t) { }
    painel = null;
  }
  private void atualizarMonitor() {
    if (painel == null) return;
    JSONObject e = ultimoJson;
    if (e == null) { tvHs.setText("— H/s"); tvShares.setText("aguardando o servidor local…"); tvInfo.setText(""); return; }
    boolean ativo = e.optBoolean("ativo");
    tvHs.setText(ativo ? Status.fmtHs(e.optDouble("hashrate", 0)) : "parado");
    tvShares.setText("aceitas " + e.optLong("aceitas") + " · rejeitadas " + e.optLong("rejeitadas"));
    StringBuilder i = new StringBuilder();
    String pausa = e.optString("pausa", "");
    if (ativo && !pausa.isEmpty()) i.append("pausado: ").append(pausa);
    else if (ativo && !e.optBoolean("conectado")) i.append(e.optString("pool_status", "conectando à pool…"));
    double tp = e.optDouble("temperatura", -1), bt = e.optDouble("bateria", -1);
    if (tp > 0) i.append(i.length() > 0 ? " · " : "").append(Math.round(tp)).append(" °C");
    if (bt >= 0) i.append(i.length() > 0 ? " · " : "").append("bat ").append(Math.round(bt)).append("%");
    tvInfo.setText(i.toString());
  }

  private Notification montar(Status s) {
    // tocar na notificação abre o monitor flutuante; o botão "App" abre a interface completa
    PendingIntent abrir = PendingIntent.getActivity(this, 0, new Intent(this, MainActivity.class).putExtra("monitor", true).addFlags(Intent.FLAG_ACTIVITY_SINGLE_TOP), PendingIntent.FLAG_IMMUTABLE | PendingIntent.FLAG_UPDATE_CURRENT);
    PendingIntent app = PendingIntent.getActivity(this, 3, new Intent(this, MainActivity.class).addFlags(Intent.FLAG_ACTIVITY_SINGLE_TOP), PendingIntent.FLAG_IMMUTABLE | PendingIntent.FLAG_UPDATE_CURRENT);
    Notification.Builder b = new Notification.Builder(this, CANAL).setSmallIcon(R.drawable.ic_stat_miner).setContentTitle(s.titulo).setContentText(s.texto)
      .setStyle(new Notification.BigTextStyle().bigText(s.texto)).setOngoing(true).setOnlyAlertOnce(true).setShowWhen(false).setCategory(Notification.CATEGORY_SERVICE).setContentIntent(abrir);
    if (s.ativo) b.addAction(new Notification.Action.Builder(null, "Parar", servico(ACAO_PARAR, 1)).build());
    b.addAction(new Notification.Action.Builder(null, "App", app).build());
    b.addAction(new Notification.Action.Builder(null, "Sair", servico(ACAO_SAIR, 2)).build());
    return b.build();
  }
  private PendingIntent servico(String acao, int cod) { return PendingIntent.getService(this, cod, new Intent(this, MinerService.class).setAction(acao), PendingIntent.FLAG_IMMUTABLE | PendingIntent.FLAG_UPDATE_CURRENT); }
}
