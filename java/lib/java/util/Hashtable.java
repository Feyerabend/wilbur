package java.util;

public class Hashtable extends Dictionary implements Cloneable {
    private Object[] ks, vs;
    private int n;
    public Hashtable() { this(16); }
    public Hashtable(int cap) { cap = Math.max(cap, 4); ks = new Object[cap]; vs = new Object[cap]; }
    private int slot(Object k) {
        int i = (k.hashCode() & 0x7fffffff) % ks.length;
        while (ks[i] != null && !ks[i].equals(k)) i = (i + 1) % ks.length;
        return i;
    }
    public int size() { return n; }
    public boolean isEmpty() { return n == 0; }
    public synchronized Object get(Object k) { return vs[slot(k)]; }
    public synchronized boolean containsKey(Object k) { return ks[slot(k)] != null; }
    public synchronized boolean contains(Object v) { for (int i = 0; i < vs.length; i++) if (vs[i] != null && vs[i].equals(v)) return true; return false; }
    private void resize(int cap) {
        Object[] k = ks, v = vs;
        ks = new Object[cap]; vs = new Object[cap]; n = 0;
        for (int i = 0; i < k.length; i++) if (k[i] != null) put(k[i], v[i]);
    }
    public synchronized Object put(Object k, Object v) {
        if (v == null) throw new NullPointerException();
        if ((n + 1) * 4 > ks.length * 3) resize(ks.length * 2);
        int i = slot(k);
        Object old = vs[i];
        if (ks[i] == null) { ks[i] = k; n++; }
        vs[i] = v;
        return old;
    }
    public synchronized Object remove(Object k) {
        int i = slot(k);
        Object old = vs[i];
        if (ks[i] != null) { ks[i] = null; vs[i] = null; resize(ks.length); }
        return old;
    }
    public synchronized void clear() { ks = new Object[16]; vs = new Object[16]; n = 0; }
    private Enumeration list(Object[] a) {
        Object[] r = new Object[n];
        int m = 0;
        for (int i = 0; i < a.length; i++) if (a[i] != null) r[m++] = a[i];
        return new Elements(r, m);
    }
    public synchronized Enumeration keys() { return list(ks); }
    public synchronized Enumeration elements() { return list(vs); }
    public synchronized String toString() {
        StringBuffer b = new StringBuffer("{");
        for (int i = 0, m = 0; i < ks.length; i++) if (ks[i] != null) { if (m++ > 0) b.append(", "); b.append(ks[i]).append("=").append(vs[i]); }
        return b.append("}").toString();
    }
}
