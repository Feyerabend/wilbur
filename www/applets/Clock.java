import java.applet.Applet;
import java.awt.*;
import java.util.Date;

/* An analog clock. A second thread asks for a new picture every second. */
public class Clock extends Applet implements Runnable {
    Thread ticker;

    public void start() { ticker = new Thread(this); ticker.start(); }
    public void stop() { ticker.stop(); }
    public void run() {
        while (true) {
            repaint();
            try { Thread.sleep(1000); } catch (InterruptedException e) { return; }
        }
    }
    void hand(Graphics g, double turn, int length, Color c) {
        int m = size().width / 2;
        double a = turn * 2 * Math.PI;
        g.setColor(c);
        g.drawLine(m, m, m + (int) (length * Math.sin(a)), m - (int) (length * Math.cos(a)));
    }
    public void paint(Graphics g) {
        Date now = new Date();
        int m = size().width / 2;
        g.setColor(Color.white);
        g.fillOval(2, 2, 2 * m - 4, 2 * m - 4);
        g.setColor(Color.black);
        g.drawOval(2, 2, 2 * m - 4, 2 * m - 4);
        for (int i = 0; i < 12; i++) {
            double a = i * Math.PI / 6;
            g.fillRect(m + (int) ((m - 10) * Math.sin(a)) - 1, m - (int) ((m - 10) * Math.cos(a)) - 1, 3, 3);
        }
        hand(g, (now.getHours() * 60 + now.getMinutes()) / 720.0, m * 5 / 10, Color.black);
        hand(g, now.getMinutes() / 60.0, m * 7 / 10, Color.black);
        hand(g, now.getSeconds() / 60.0, m * 8 / 10, Color.red);
    }
}
