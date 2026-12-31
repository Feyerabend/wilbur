package java.lang;

public final class Double extends Number {
    public static final double POSITIVE_INFINITY = 1.0 / 0.0, NEGATIVE_INFINITY = -1.0 / 0.0, NaN = 0.0 / 0.0,
        MAX_VALUE = 1.7976931348623157e308, MIN_VALUE = 4.9e-324;
    private double v;
    public Double(double d) { v = d; }
    public Double(String s) { v = parse(s); }
    public int intValue() { return (int) v; }
    public long longValue() { return (long) v; }
    public float floatValue() { return (float) v; }
    public double doubleValue() { return v; }
    public int hashCode() { long l = doubleToLongBits(v); return (int) (l ^ l >>> 32); }
    public boolean equals(Object o) { return o instanceof Double && doubleToLongBits(((Double) o).v) == doubleToLongBits(v); }
    public String toString() { return toString(v); }
    public boolean isNaN() { return v != v; }
    public static boolean isNaN(double d) { return d != d; }
    public static boolean isInfinite(double d) { return d == POSITIVE_INFINITY || d == NEGATIVE_INFINITY; }
    public static native String toString(double d);
    public static native long doubleToLongBits(double d);
    public static native double longBitsToDouble(long l);
    static native double parse(String s);
    public static Double valueOf(double d) { return new Double(d); }
    public static Double valueOf(String s) { return new Double(parse(s)); }
}
