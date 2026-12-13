package lat.alexevs.qminer;
import org.json.JSONArray;
import org.json.JSONObject;
/** Converte o JSON de /api/estado nas duas linhas da notificação. Lógica pura (testável fora do Android). */
public final class Status {
  public final String titulo, texto; public final boolean ativo;
  private Status(String t, String x, boolean a) { titulo = t; texto = x; ativo = a; }
  public static Status de(JSONObject e) {
    if (e == null) return new Status("QuantumMiner", "Aguardando o servidor local…", false);
    boolean ativo = e.optBoolean("ativo");
    if (!ativo) return new Status("QuantumMiner · parado", "Abra o app e toque em Iniciar para minerar", false);
    String pausa = e.optString("pausa", "");
    if (!pausa.isEmpty()) return new Status("QuantumMiner · pausado", pausa, true);
    if (!e.optBoolean("conectado")) return new Status("QuantumMiner · conectando", e.optString("pool_status", "conectando à pool…"), true);
    StringBuilder s = new StringBuilder();
    s.append(fmtHs(e.optDouble("hashrate", 0))).append(" · aceitas ").append(e.optLong("aceitas")).append(" · rejeitadas ").append(e.optLong("rejeitadas"));
    double t = e.optDouble("temperatura", -1), b = e.optDouble("bateria", -1);
    if (t > 0) s.append(" · ").append(Math.round(t)).append(" °C");
    if (b >= 0) s.append(" · bat ").append(Math.round(b)).append("%");
    return new Status("QuantumMiner · minerando", s.toString(), true);
  }
  static String fmtHs(double h) { return h >= 1000 ? String.format(java.util.Locale.US, "%.2f kH/s", h / 1000) : String.format(java.util.Locale.US, "%.1f H/s", h); }
  /** O token da API vem embutido na página inicial; extrai os 32 hex. */
  public static String tokenDe(String html) {
    java.util.regex.Matcher m = java.util.regex.Pattern.compile("[0-9a-f]{32}").matcher(html == null ? "" : html);
    return m.find() ? m.group() : null;
  }
}
