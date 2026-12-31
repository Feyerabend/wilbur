package java.util;

class Elements implements Enumeration {
    private Object[] a;
    private int n, i;
    Elements(Object[] a, int n) { this.a = a; this.n = n; }
    public boolean hasMoreElements() { return i < n; }
    public Object nextElement() { if (i >= n) throw new NoSuchElementException(); return a[i++]; }
}
