package java.lang;

public final class Long extends Number {
    public static final long MIN_VALUE = 0x8000000000000000L, MAX_VALUE = 0x7fffffffffffffffL;
    private long v;
    public Long(long l) { v = l; }
    public int intValue() { return (int) v; }
    public long longValue() { return v; }
    public float floatValue() { return v; }
    public double doubleValue() { return v; }
    public int hashCode() { return (int) (v ^ v >>> 32); }
    public boolean equals(Object o) { return o instanceof Long && ((Long) o).v == v; }
    public String toString() { return toString(v); }
    public static String toString(long l) { return toString(l, 10); }
    public static String toString(long l, int radix) {
        if (radix < 2 || radix > 36) radix = 10;
        char[] c = new char[65];
        int n = 65;
        boolean neg = l < 0;
        if (!neg) l = -l;
        do c[--n] = Character.forDigit((int) -(l % radix), radix); while ((l /= radix) != 0);
        if (neg) c[--n] = '-';
        return new String(c, n, 65 - n);
    }
    public static long parseLong(String s) { return parseLong(s, 10); }
    public static long parseLong(String s, int radix) {
        int i = 0, n = s == null ? 0 : s.length();
        boolean neg = n > 1 && s.charAt(0) == '-';
        if (neg) i = 1;
        if (n == 0) throw new NumberFormatException(s);
        long r = 0;
        for (; i < n; i++) {
            int d = Character.digit(s.charAt(i), radix);
            if (d < 0 || r < (MIN_VALUE + d) / radix) throw new NumberFormatException(s);
            r = r * radix - d;
        }
        return neg ? r : -r;
    }
    public static Long valueOf(long l) { return new Long(l); }
}
