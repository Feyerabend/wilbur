package java.util;

public class StringTokenizer implements Enumeration {
    private String s, d;
    private int at;
    private boolean keep;
    public StringTokenizer(String s) { this(s, " \t\n\r", false); }
    public StringTokenizer(String s, String d) { this(s, d, false); }
    public StringTokenizer(String s, String d, boolean keep) { this.s = s; this.d = d; this.keep = keep; }
    private void skip() { while (!keep && at < s.length() && d.indexOf(s.charAt(at)) >= 0) at++; }
    public boolean hasMoreTokens() { skip(); return at < s.length(); }
    public String nextToken() {
        skip();
        if (at >= s.length()) throw new NoSuchElementException();
        int a = at;
        while (at < s.length() && d.indexOf(s.charAt(at)) < 0) at++;
        if (keep && at == a) at++;
        return s.substring(a, at);
    }
    public String nextToken(String d) { this.d = d; return nextToken(); }
    public boolean hasMoreElements() { return hasMoreTokens(); }
    public Object nextElement() { return nextToken(); }
    public int countTokens() { int a = at, n = 0; while (hasMoreTokens()) { nextToken(); n++; } at = a; return n; }
}
