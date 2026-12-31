package java.util;

public abstract class Dictionary {
    public abstract int size();
    public abstract boolean isEmpty();
    public abstract Enumeration keys();
    public abstract Enumeration elements();
    public abstract Object get(Object k);
    public abstract Object put(Object k, Object v);
    public abstract Object remove(Object k);
}
