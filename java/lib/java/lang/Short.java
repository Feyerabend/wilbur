package java.lang;

/* From Java 1.1; the compiler insists on it. */
public final class Short extends Number {
    private short v;
    public Short(short x) { v = x; }
    public int intValue() { return v; }
    public long longValue() { return v; }
    public float floatValue() { return v; }
    public double doubleValue() { return v; }
    public int hashCode() { return v; }
    public boolean equals(Object o) { return o instanceof Short && ((Short) o).v == v; }
    public String toString() { return String.valueOf((int) v); }
    public static Short valueOf(short x) { return new Short(x); }
}
