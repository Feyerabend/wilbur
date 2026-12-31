import java.applet.Applet;
import java.awt.*;
import java.util.*;

/* Applets that misbehave, chosen by HOW. */
public class Bad extends Applet implements Runnable {
    static Vector keep = new Vector();
    Bad next;
    void deep() { deep(); }
    public void run() { while (true) ; }
    public void init() {
        String how = getParameter("HOW");
        System.out.println("start " + how);
        if (how.equals("loop")) while (true) ;
        if (how.equals("memory")) while (true) keep.addElement(new int[1000]);
        if (how.equals("small")) while (true) { Bad b = new Bad(); b.next = next; next = b; }
        if (how.equals("deep")) deep();
        if (how.equals("throw")) throw new RuntimeException("on purpose");
        if (how.equals("threads")) while (true) new Thread(this).start();
        if (how.equals("images")) while (true) keep.addElement(createImage(2000, 2000));
        if (how.equals("strings")) { String s = "x"; while (true) s = s + s; }
        if (how.equals("intern")) for (int i = 0; ; i++) ("a long enough string to matter " + i).intern();
        if (how.equals("copy")) { int[] a = new int[4000000]; while (true) System.arraycopy(a, 0, a, 1, a.length - 1); }
        if (how.equals("lock")) { Object a = new Object(), b = new Object(); new Locker(a, b).start();
            synchronized (b) { try { Thread.sleep(50); } catch (InterruptedException e) {} synchronized (a) {} } }
        if (how.equals("classes")) for (int i = 0; ; i++) try { Class.forName("No" + i); } catch (ClassNotFoundException e) {}
        if (how.equals("status")) while (true) showStatus("x");
        if (how.equals("open")) while (true) try { getAppletContext().showDocument(new java.net.URL("file:///etc/passwd")); } catch (java.net.MalformedURLException e) {}
        if (how.equals("catch")) while (true) try { deep(); } catch (Throwable t) {}
        if (how.equals("print")) while (true) System.out.print("");
        if (how.equals("draw")) { Graphics g = createImage(1500, 1500).getGraphics(); while (true) { g.fillOval(0, 0, 1500, 1500); g.drawString(how, 5, 5); } }
        if (how.equals("missing")) new Gone();
        if (how.equals("negative")) { createImage(-5, 1 << 30); int[] a = new int[-1]; }
    }
    public void paint(Graphics g) { if ("paint".equals(getParameter("HOW"))) while (true) ; g.drawString("still here", 10, 20); }
}
class Locker extends Thread {
    Object a, b;
    Locker(Object a, Object b) { this.a = a; this.b = b; }
    public void run() { synchronized (a) { Thread.yield(); try { sleep(50); } catch (InterruptedException e) {} synchronized (b) {} } }
}
class Gone { }
