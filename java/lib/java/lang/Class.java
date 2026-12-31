package java.lang;

public final class Class {
    private Class() {}
    public native String getName();
    public static native Class forName(String name) throws ClassNotFoundException;
    public native Object newInstance() throws InstantiationException, IllegalAccessException;
    public String toString() { return "class " + getName(); }
}
