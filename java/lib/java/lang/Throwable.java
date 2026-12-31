package java.lang;

public class Throwable {
    private String message;
    public Throwable() {}
    public Throwable(String m) { message = m; }
    public String getMessage() { return message; }
    public String toString() { return message == null ? getClass().getName() : getClass().getName() + ": " + message; }
    public void printStackTrace() { System.err.println(this); }
    public Throwable fillInStackTrace() { return this; }
}
