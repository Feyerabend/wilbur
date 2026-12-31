package java.lang;

public final class Float extends Number {
    public static final float POSITIVE_INFINITY = 1.0f / 0.0f, NEGATIVE_INFINITY = -1.0f / 0.0f, NaN = 0.0f / 0.0f,
        MAX_VALUE = 3.4028235e38f, MIN_VALUE = 1.4e-45f;
    private float v;
    public Float(float f) { v = f; }
    public Float(double d) { v = (float) d; }
    public Float(String s) { v = (float) Double.parse(s); }
    public int intValue() { return (int) v; }
    public long longValue() { return (long) v; }
    public float floatValue() { return v; }
    public double doubleValue() { return v; }
    public int hashCode() { return (int) (v * 31); }
    public boolean equals(Object o) { return o instanceof Float && ((Float) o).v == v; }
    public String toString() { return toString(v); }
    public static native String toString(float f);
    public static Float valueOf(float f) { return new Float(f); }
    public static Float valueOf(String s) { return new Float(s); }
}
