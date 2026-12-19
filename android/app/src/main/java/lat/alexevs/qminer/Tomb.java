package lat.alexevs.qminer;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.List;
/** Leitor mínimo do tombstone (protobuf) do Android: thread que caiu, sinal, endereço, mensagem de abort e últimas linhas de log. */
final class Tomb {
  private final byte[] b;
  private long tid = -1, falha = -1; private int sinal = 0; private String sinalNome = "", codigo = "", abort = "";
  private boolean libMapeada; private final StringBuilder causas = new StringBuilder();
  private final List<int[]> threads = new ArrayList<>(), logs = new ArrayList<>();
  private Tomb(byte[] b) { this.b = b; }
  private interface F { void on(int campo, int tipo, long v, int s, int e); }
  private long varint(int[] p) { long r = 0; int sh = 0; while (true) { int c = b[p[0]++] & 0xff; r |= (long) (c & 0x7f) << sh; if ((c & 0x80) == 0) break; sh += 7; } return r; }
  private void walk(int s, int e, F f) {
    int[] p = {s};
    while (p[0] < e) {
      long tag = varint(p); int campo = (int) (tag >>> 3), t = (int) (tag & 7);
      if (t == 0) f.on(campo, 0, varint(p), 0, 0);
      else if (t == 2) { int len = (int) varint(p), st = p[0]; p[0] += len; if (p[0] > e) return; f.on(campo, 2, 0, st, st + len); }
      else if (t == 1) { p[0] += 8; } else if (t == 5) { p[0] += 4; } else return;
    }
  }
  private String str(int s, int e) { return new String(b, s, e - s, StandardCharsets.UTF_8); }
  private String campoStr(int s, int e, int alvo) { final String[] r = {""}; walk(s, e, (c, t, v, a, z) -> { if (c == alvo && t == 2) r[0] = str(a, z); }); return r[0]; }

  static String relatorio(byte[] dados) {
    try {
      Tomb t = new Tomb(dados);
      t.walk(0, dados.length, (c, tp, v, s, e) -> {
        if (c == 6 && tp == 0) t.tid = v;
        else if (c == 10 && tp == 2) t.walk(s, e, (c2, tp2, v2, s2, e2) -> {
          if (c2 == 1) t.sinal = (int) v2; else if (c2 == 2) t.sinalNome = t.str(s2, e2); else if (c2 == 4) t.codigo = t.str(s2, e2); else if (c2 == 9) t.falha = v2; });
        else if (c == 14 && tp == 2) t.abort = t.str(s, e);
        else if (c == 15 && tp == 2) t.causas.append("  causa: ").append(t.campoStr(s, e, 1)).append('\n');
        else if (c == 16 && tp == 2) t.threads.add(new int[]{s, e});
        else if (c == 17 && tp == 2) { if (t.campoStr(s, e, 7).contains("alexevs_qminer")) t.libMapeada = true; }
        else if (c == 18 && tp == 2) t.logs.add(new int[]{s, e});
      });
      return t.montar();
    } catch (Throwable x) { return "(não consegui ler o tombstone: " + x + ")"; }
  }

  private String montar() {
    StringBuilder o = new StringBuilder();
    o.append("sinal ").append(sinal).append(' ').append(sinalNome).append(' ').append(codigo).append(" · endereço ").append(falha >= 0 ? "0x" + Long.toHexString(falha) : "?").append('\n');
    if (!abort.isEmpty()) o.append("abort: ").append(abort).append('\n');
    o.append(causas);
    o.append("libalexevs_qminer.so carregada no processo: ").append(libMapeada ? "SIM" : "NÃO").append('\n');
    for (int[] th : threads) {
      final long[] id = {-1}; final String[] nome = {""}; final List<int[]> frames = new ArrayList<>();
      walk(th[0], th[1], (c, tp, v, s, e) -> { if (c == 2 && tp == 2) { // valor do mapa = Thread
        walk(s, e, (c2, tp2, v2, s2, e2) -> { if (c2 == 1 && tp2 == 0) id[0] = v2; else if (c2 == 2 && tp2 == 2) nome[0] = str(s2, e2); else if (c2 == 4 && tp2 == 2) frames.add(new int[]{s2, e2}); }); } });
      StringBuilder fr = new StringBuilder(); boolean nosso = false; int n = 0;
      for (int[] f : frames) {
        final long[] rel = {0}; final String[] fn = {""}, arq = {""};
        walk(f[0], f[1], (c, tp, v, s, e) -> { if (c == 1 && tp == 0) rel[0] = v; else if (c == 4 && tp == 2) fn[0] = str(s, e); else if (c == 6 && tp == 2) arq[0] = str(s, e); });
        if (arq[0].contains("alexevs_qminer")) nosso = true;
        if (n++ < 28) fr.append("   ").append(arq[0].substring(arq[0].lastIndexOf('/') + 1)).append("+0x").append(Long.toHexString(rel[0])).append(' ').append(fn[0]).append('\n');
      }
      boolean crash = id[0] == tid;
      if (crash || nosso) o.append(crash ? "THREAD QUE CAIU: " : "thread com frames do minerador: ").append(nome[0]).append(" (tid ").append(id[0]).append(")\n").append(fr);
    }
    List<String> linhas = new ArrayList<>();
    for (int[] lb : logs) walk(lb[0], lb[1], (c, tp, v, s, e) -> { if (c == 2 && tp == 2) linhas.add(campoStr(s, e, 5) + ": " + campoStr(s, e, 6)); });
    o.append("últimas linhas de log (").append(linhas.size()).append("):\n");
    for (int i = Math.max(0, linhas.size() - 25); i < linhas.size(); i++) o.append("  ").append(linhas.get(i)).append('\n');
    return o.toString();
  }
}
