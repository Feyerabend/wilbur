package java.lang;

/* From Java 1.1; the compiler insists on it. */
public final class Byte extends Number {
    private byte v;
    public Byte(byte x) { v = x; }
    public int intValue() { return v; }
    public long longValue() { return v; }
    public float floatValue() { return v; }
    public double doubleValue() { return v; }
    public int hashCode() { return v; }
    public boolean equals(Object o) { return o instanceof Byte && ((Byte) o).v == v; }
    public String toString() { return String.valueOf((int) v); }
    public static Byte valueOf(byte x) { return new Byte(x); }
}
