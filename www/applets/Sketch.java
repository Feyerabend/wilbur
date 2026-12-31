import java.applet.Applet;
import java.awt.*;

/* Draw with the mouse. Everything goes onto an image in memory first,
   so that nothing is lost when the browser asks for the picture again. */
public class Sketch extends Applet {
    Image picture;
    Graphics pen;
    int lastX, lastY;
    Color[] colors = {Color.black, Color.red, Color.blue, new Color(0, 128, 0)};

    public void init() {
        setLayout(new BorderLayout());
        Panel row = new Panel();
        for (int i = 0; i < colors.length; i++) {
            Button b = new Button(" ");
            b.setBackground(colors[i]);
            row.add(b);
        }
        row.add(new Button("Clear"));
        add("South", row);
        picture = createImage(size().width, size().height);
        pen = picture.getGraphics();
        clear();
    }
    void clear() {
        Color c = pen.getColor();
        pen.setColor(Color.white);
        pen.fillRect(0, 0, size().width, size().height);
        pen.setColor(c);
    }
    public boolean action(Event e, Object label) {
        if (label.equals("Clear")) clear();
        else pen.setColor(((Component) e.target).getBackground());
        repaint();
        return true;
    }
    public boolean mouseDown(Event e, int x, int y) {
        lastX = x;
        lastY = y;
        return true;
    }
    public boolean mouseDrag(Event e, int x, int y) {
        pen.drawLine(lastX, lastY, x, y);
        pen.drawLine(lastX + 1, lastY, x + 1, y);
        lastX = x;
        lastY = y;
        repaint();
        return true;
    }
    public void update(Graphics g) { paint(g); }
    public void paint(Graphics g) { g.drawImage(picture, 0, 0, this); }
}
