package lat.alexevs.qminer;
public final class Native {
  static { System.loadLibrary("alexevs_qminer"); }
  public static native void iniciar(String home);
  public static native void parar();
  /** Temperatura da bateria (°C) e carga (%) lidas pelo BatteryManager; -1 = sem leitura. */
  public static native void telemetria(double temp, double bat);
}
