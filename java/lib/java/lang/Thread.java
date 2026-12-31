package java.lang;

public class Thread implements Runnable {
    public static final int MIN_PRIORITY = 1, NORM_PRIORITY = 5, MAX_PRIORITY = 10;
    private static int count;
    private Runnable target;
    private String name;
    private int priority = NORM_PRIORITY;
    private boolean daemon;
    public Thread() { this(null, null); }
    public Thread(Runnable r) { this(r, null); }
    public Thread(String name) { this(null, name); }
    public Thread(Runnable r, String n) { target = r; name = n == null ? "Thread-" + count++ : n; }
    public void run() { if (target != null) target.run(); }
    public native void start();
    public final native void stop();
    public final native void suspend();
    public final native void resume();
    public final native boolean isAlive();
    public native void interrupt();
    public static native Thread currentThread();
    public static native void yield();
    public static native void sleep(long ms) throws InterruptedException;
    public final void join() throws InterruptedException { while (isAlive()) sleep(20L); }
    public final void join(long ms) throws InterruptedException { for (; ms > 0 && isAlive(); ms -= 20) sleep(20L); }
    public final String getName() { return name; }
    public final void setName(String n) { name = n; }
    public final int getPriority() { return priority; }
    public final void setPriority(int p) { priority = p; }
    public final boolean isDaemon() { return daemon; }
    public final void setDaemon(boolean d) { daemon = d; }
    public String toString() { return "Thread[" + name + "," + priority + "]"; }
}
