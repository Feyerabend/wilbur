package java.util;

public class Date {
    private long t;
    public Date() { t = System.currentTimeMillis(); }
    public Date(long t) { this.t = t; }
    public Date(int y, int m, int d) { this(y, m, d, 0, 0, 0); }
    public Date(int y, int m, int d, int h, int min) { this(y, m, d, h, min, 0); }
    public Date(int y, int m, int d, int h, int min, int s) { t = make(y, m, d, h, min, s); }
    private static native long make(int y, int m, int d, int h, int min, int s);
    private static native int part(long t, int which);
    private static native String text(long t);
    public int getSeconds() { return part(t, 0); }
    public int getMinutes() { return part(t, 1); }
    public int getHours() { return part(t, 2); }
    public int getDate() { return part(t, 3); }
    public int getMonth() { return part(t, 4); }
    public int getYear() { return part(t, 5); }
    public int getDay() { return part(t, 6); }
    public int getTimezoneOffset() { return part(t, 7); }
    public long getTime() { return t; }
    public void setTime(long t) { this.t = t; }
    public boolean before(Date d) { return t < d.t; }
    public boolean after(Date d) { return t > d.t; }
    public boolean equals(Object o) { return o instanceof Date && ((Date) o).t == t; }
    public int hashCode() { return (int) (t ^ t >> 32); }
    public String toString() { return text(t); }
    public String toLocaleString() { return text(t); }
}
