package lat.alexevs.qminer;
public final class Native {
  static { System.loadLibrary("alexevs_qminer"); }
  public static native void iniciar(String home);
  public static native void parar();
}
