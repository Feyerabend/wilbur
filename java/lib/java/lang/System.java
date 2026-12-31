package java.lang;

public final class System {
    private System() {}
    public static java.io.PrintStream out = new java.io.PrintStream(), err = out;
    public static native long currentTimeMillis();
    public static native void arraycopy(Object from, int i, Object to, int j, int n);
    public static int identityHashCode(Object o) { return o == null ? 0 : o.hashCode(); }
    public static void gc() {}
    public static void exit(int code) { throw new SecurityException("an applet may not exit the browser"); }
    public static String getProperty(String k) {
        if (k.equals("java.version")) return "1.0.2";
        if (k.equals("java.vendor")) return "Wilbur";
        if (k.equals("file.separator") || k.equals("os.name")) return "/";
        if (k.equals("line.separator")) return "\n";
        throw new SecurityException("an applet may not read " + k);
    }
}
