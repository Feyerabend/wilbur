package java.lang;

public final class StringBuffer {
    private char[] v;
    private int n;
    public StringBuffer() { v = new char[16]; }
    public StringBuffer(int cap) { v = new char[cap]; }
    public StringBuffer(String s) { v = new char[s.length() + 16]; append(s); }
    public int length() { return n; }
    public int capacity() { return v.length; }
    public void ensureCapacity(int cap) {
        if (cap <= v.length) return;
        char[] w = new char[Math.max(cap, v.length * 2 + 2)];
        System.arraycopy(v, 0, w, 0, n);
        v = w;
    }
    public void setLength(int len) {
        ensureCapacity(len);
        for (int i = n; i < len; i++) v[i] = 0;
        n = len;
    }
    public char charAt(int i) { if (i >= n) throw new StringIndexOutOfBoundsException(i); return v[i]; }
    public void setCharAt(int i, char c) { if (i >= n) throw new StringIndexOutOfBoundsException(i); v[i] = c; }
    public StringBuffer append(String s) {
        if (s == null) s = "null";
        int k = s.length();
        ensureCapacity(n + k);
        s.getChars(0, k, v, n);
        n += k;
        return this;
    }
    public StringBuffer append(Object o) { return append(String.valueOf(o)); }
    public StringBuffer append(char[] c) { return append(new String(c)); }
    public StringBuffer append(boolean b) { return append(String.valueOf(b)); }
    public StringBuffer append(char c) { ensureCapacity(n + 1); v[n++] = c; return this; }
    public StringBuffer append(int i) { return append(Integer.toString(i)); }
    public StringBuffer append(long l) { return append(Long.toString(l)); }
    public StringBuffer append(float f) { return append(Float.toString(f)); }
    public StringBuffer append(double d) { return append(Double.toString(d)); }
    public StringBuffer insert(int at, String s) {
        if (at < 0 || at > n) throw new StringIndexOutOfBoundsException(at);
        int k = s.length();
        ensureCapacity(n + k);
        System.arraycopy(v, at, v, at + k, n - at);
        s.getChars(0, k, v, at);
        n += k;
        return this;
    }
    public StringBuffer insert(int at, Object o) { return insert(at, String.valueOf(o)); }
    public StringBuffer insert(int at, char c) { return insert(at, String.valueOf(c)); }
    public StringBuffer insert(int at, int i) { return insert(at, String.valueOf(i)); }
    public StringBuffer reverse() {
        for (int i = 0, j = n - 1; i < j; i++, j--) { char c = v[i]; v[i] = v[j]; v[j] = c; }
        return this;
    }
    public String toString() { return new String(v, 0, n); }
}
