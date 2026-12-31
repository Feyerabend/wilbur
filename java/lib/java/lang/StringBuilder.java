package java.lang;

/* From Java 5 (2004). Compilers of today use it where those of 1996 used StringBuffer. */
public final class StringBuilder {
    private StringBuffer b = new StringBuffer();
    public StringBuilder() {}
    public StringBuilder(String s) { b.append(s); }
    public StringBuilder append(String s) { b.append(s); return this; }
    public StringBuilder append(Object o) { b.append(o); return this; }
    public StringBuilder append(boolean x) { b.append(x); return this; }
    public StringBuilder append(char x) { b.append(x); return this; }
    public StringBuilder append(int x) { b.append(x); return this; }
    public StringBuilder append(long x) { b.append(x); return this; }
    public StringBuilder append(float x) { b.append(x); return this; }
    public StringBuilder append(double x) { b.append(x); return this; }
    public String toString() { return b.toString(); }
}
