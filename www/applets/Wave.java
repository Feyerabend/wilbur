import java.applet.Applet;
import java.awt.*;

/* A headline that rolls like water. Each picture is finished in memory
   before it is shown, which keeps the letters from flickering. */
public class Wave extends Applet implements Runnable {
    String text;
    Image page;
    Thread roller;
    int step;

    public void init() {
        text = getParameter("TEXT");
        if (text == null) text = "Hello";
        page = createImage(size().width, size().height);
    }
    public void start() { roller = new Thread(this); roller.start(); }
    public void stop() { roller.stop(); }
    public void run() {
        while (true) {
            step++;
            repaint();
            try { Thread.sleep(60); } catch (InterruptedException e) { return; }
        }
    }
    public void update(Graphics g) { paint(g); }
    public void paint(Graphics screen) {
        Graphics g = page.getGraphics();
        Font f = new Font("TimesRoman", Font.BOLD, 36);
        FontMetrics m = getFontMetrics(f);
        g.setColor(Color.black);
        g.fillRect(0, 0, size().width, size().height);
        g.setFont(f);
        int x = (size().width - m.stringWidth(text)) / 2;
        for (int i = 0; i < text.length(); i++) {
            double a = (step + 4 * i) / 8.0;
            g.setColor(Color.getHSBColor((float) ((step + 5 * i) % 100 / 100.0), 0.7f, 1.0f));
            g.drawString(text.substring(i, i + 1), x, size().height / 2 + 12 + (int) (10 * Math.sin(a)));
            x += m.charWidth(text.charAt(i));
        }
        screen.drawImage(page, 0, 0, this);
    }
}
