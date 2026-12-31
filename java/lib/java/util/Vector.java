package java.util;

public class Vector implements Cloneable {
    protected Object[] elementData;
    protected int elementCount;
    protected int capacityIncrement;
    public Vector() { this(10); }
    public Vector(int cap) { elementData = new Object[cap]; }
    public Vector(int cap, int inc) { this(cap); capacityIncrement = inc; }
    public final synchronized void ensureCapacity(int n) {
        if (n <= elementData.length) return;
        Object[] a = new Object[Math.max(n, capacityIncrement > 0 ? elementData.length + capacityIncrement : elementData.length * 2)];
        System.arraycopy(elementData, 0, a, 0, elementCount);
        elementData = a;
    }
    private void in(int i, int n) { if (i < 0 || i >= n) throw new ArrayIndexOutOfBoundsException(i); }
    public final int size() { return elementCount; }
    public final int capacity() { return elementData.length; }
    public final boolean isEmpty() { return elementCount == 0; }
    public final synchronized void copyInto(Object[] a) { System.arraycopy(elementData, 0, a, 0, elementCount); }
    public final synchronized Object elementAt(int i) { in(i, elementCount); return elementData[i]; }
    public final synchronized Object firstElement() { if (elementCount == 0) throw new NoSuchElementException(); return elementData[0]; }
    public final synchronized Object lastElement() { if (elementCount == 0) throw new NoSuchElementException(); return elementData[elementCount - 1]; }
    public final synchronized void setElementAt(Object o, int i) { in(i, elementCount); elementData[i] = o; }
    public final synchronized void addElement(Object o) { ensureCapacity(elementCount + 1); elementData[elementCount++] = o; }
    public final synchronized void insertElementAt(Object o, int i) {
        in(i, elementCount + 1);
        ensureCapacity(elementCount + 1);
        System.arraycopy(elementData, i, elementData, i + 1, elementCount - i);
        elementData[i] = o; elementCount++;
    }
    public final synchronized void removeElementAt(int i) {
        in(i, elementCount);
        System.arraycopy(elementData, i + 1, elementData, i, elementCount - i - 1);
        elementData[--elementCount] = null;
    }
    public final boolean removeElement(Object o) { int i = indexOf(o); if (i < 0) return false; removeElementAt(i); return true; }
    public final synchronized void removeAllElements() { while (elementCount > 0) elementData[--elementCount] = null; }
    public final synchronized void setSize(int n) { ensureCapacity(n); while (elementCount > n) elementData[--elementCount] = null; elementCount = n; }
    public final int indexOf(Object o) { return indexOf(o, 0); }
    public final synchronized int indexOf(Object o, int i) { for (; i < elementCount; i++) if (o.equals(elementData[i])) return i; return -1; }
    public final synchronized int lastIndexOf(Object o) { for (int i = elementCount - 1; i >= 0; i--) if (o.equals(elementData[i])) return i; return -1; }
    public final boolean contains(Object o) { return indexOf(o) >= 0; }
    public final Enumeration elements() { return new Elements(elementData, elementCount); }
    public synchronized Object clone() {
        Vector v = new Vector(elementCount + 1);
        System.arraycopy(elementData, 0, v.elementData, 0, elementCount);
        v.elementCount = elementCount;
        return v;
    }
    public final synchronized String toString() {
        StringBuffer b = new StringBuffer("[");
        for (int i = 0; i < elementCount; i++) { if (i > 0) b.append(", "); b.append(elementData[i]); }
        return b.append("]").toString();
    }
}
