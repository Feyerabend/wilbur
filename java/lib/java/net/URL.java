package java.net;

/* An address only: the applet can show it or load a picture from it, not read it. */
public final class URL {
    private String s;
    public URL(String spec) throws MalformedURLException { this(null, spec); }
    public URL(URL base, String spec) throws MalformedURLException {
        s = resolve(base == null ? "" : base.s, spec);
        if (s.indexOf(':') < 1) throw new MalformedURLException(spec);
    }
    private static native String resolve(String base, String spec);
    public String getProtocol() { return s.substring(0, s.indexOf(':')); }
    public String getHost() {
        int a = s.indexOf("//");
        if (a < 0) return "";
        int b = s.indexOf('/', a + 2), c = s.indexOf(':', a + 2);
        if (b < 0) b = s.length();
        return s.substring(a + 2, c > 0 && c < b ? c : b);
    }
    public String getFile() {
        int a = s.indexOf("//"), b = a < 0 ? s.indexOf(':') + 1 : s.indexOf('/', a + 2), c = s.indexOf('#');
        return b < 0 ? "/" : s.substring(b, c < b ? s.length() : c);
    }
    public String getRef() { int c = s.indexOf('#'); return c < 0 ? null : s.substring(c + 1); }
    public String toExternalForm() { return s; }
    public String toString() { return s; }
    public int hashCode() { return s.hashCode(); }
    public boolean equals(Object o) { return o instanceof URL && ((URL) o).s.equals(s); }
}
