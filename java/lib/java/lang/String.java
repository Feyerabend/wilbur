package java.lang;

/* The characters live in the machine; only a few methods need to be native. */
public final class String {
    public String() { init(new char[0], 0, 0); }
    public String(String s) { this(s.toCharArray()); }
    public String(char[] c) { init(c, 0, c.length); }
    public String(char[] c, int off, int n) { init(c, off, n); }
    public String(StringBuffer b) { this(b.toString()); }
    private native void init(char[] c, int off, int n);
    public native int length();
    public native char charAt(int i);
    public native String substring(int from, int to);
    public native String concat(String s);
    public native int hashCode();
    public native int compareTo(String s);
    public native String intern();
    private native int find(int c, int from);
    private native int search(String s, int from);
    private native boolean same(String s);
    public native void getChars(int from, int to, char[] dst, int at);
    public String substring(int from) { return substring(from, length()); }
    public boolean equals(Object o) { return o instanceof String && same((String) o); }
    public String toString() { return this; }
    public int indexOf(int c) { return find(c, 0); }
    public int indexOf(int c, int from) { return find(c, from); }
    public int indexOf(String s) { return search(s, 0); }
    public int indexOf(String s, int from) { return search(s, from); }
    public int lastIndexOf(int c) { return lastIndexOf(c, length() - 1); }
    public int lastIndexOf(int c, int from) {
        for (int i = Math.min(from, length() - 1); i >= 0; i--) if (charAt(i) == c) return i;
        return -1;
    }
    public int lastIndexOf(String s) { return lastIndexOf(s, length()); }
    public int lastIndexOf(String s, int from) {
        for (int i = Math.min(from, length() - s.length()); i >= 0; i--) if (startsWith(s, i)) return i;
        return -1;
    }
    public boolean startsWith(String s) { return startsWith(s, 0); }
    public boolean startsWith(String s, int at) { return regionMatches(false, at, s, 0, s.length()); }
    public boolean endsWith(String s) { return startsWith(s, length() - s.length()); }
    public boolean regionMatches(int at, String s, int from, int n) { return regionMatches(false, at, s, from, n); }
    public boolean regionMatches(boolean fold, int at, String s, int from, int n) {
        if (at < 0 || from < 0 || at + n > length() || from + n > s.length()) return false;
        for (int i = 0; i < n; i++) {
            char a = charAt(at + i), b = s.charAt(from + i);
            if (a != b && !(fold && Character.toLowerCase(a) == Character.toLowerCase(b))) return false;
        }
        return true;
    }
    public boolean equalsIgnoreCase(String s) { return s != null && s.length() == length() && regionMatches(true, 0, s, 0, length()); }
    public char[] toCharArray() { char[] c = new char[length()]; getChars(0, c.length, c, 0); return c; }
    public String toLowerCase() {
        char[] c = toCharArray();
        for (int i = 0; i < c.length; i++) c[i] = Character.toLowerCase(c[i]);
        return new String(c);
    }
    public String toUpperCase() {
        char[] c = toCharArray();
        for (int i = 0; i < c.length; i++) c[i] = Character.toUpperCase(c[i]);
        return new String(c);
    }
    public String replace(char a, char b) {
        char[] c = toCharArray();
        for (int i = 0; i < c.length; i++) if (c[i] == a) c[i] = b;
        return new String(c);
    }
    public String trim() {
        int a = 0, b = length();
        while (a < b && charAt(a) <= ' ') a++;
        while (b > a && charAt(b - 1) <= ' ') b--;
        return substring(a, b);
    }
    public static String valueOf(Object o) { return o == null ? "null" : o.toString(); }
    public static String valueOf(char[] c) { return new String(c); }
    public static String valueOf(boolean b) { return b ? "true" : "false"; }
    public static String valueOf(char c) { char[] a = {c}; return new String(a); }
    public static String valueOf(int i) { return Integer.toString(i); }
    public static String valueOf(long l) { return Long.toString(l); }
    public static String valueOf(float f) { return Float.toString(f); }
    public static String valueOf(double d) { return Double.toString(d); }
}
