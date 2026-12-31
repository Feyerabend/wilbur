package java.io;

public class PrintStream {
    private native void write(String s);
    public void flush() {}
    public void print(String s) { write(String.valueOf((Object) s)); }
    public void print(Object o) { write(String.valueOf(o)); }
    public void print(char[] c) { write(new String(c)); }
    public void print(boolean x) { write(String.valueOf(x)); }
    public void print(char x) { write(String.valueOf(x)); }
    public void print(int x) { write(String.valueOf(x)); }
    public void print(long x) { write(String.valueOf(x)); }
    public void print(float x) { write(String.valueOf(x)); }
    public void print(double x) { write(String.valueOf(x)); }
    public void println() { write("\n"); }
    public void println(String s) { write(s + "\n"); }
    public void println(Object o) { write(o + "\n"); }
    public void println(char[] c) { write(new String(c) + "\n"); }
    public void println(boolean x) { write(x + "\n"); }
    public void println(char x) { write(x + "\n"); }
    public void println(int x) { write(x + "\n"); }
    public void println(long x) { write(x + "\n"); }
    public void println(float x) { write(x + "\n"); }
    public void println(double x) { write(x + "\n"); }
}
