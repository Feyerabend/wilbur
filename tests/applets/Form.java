import java.applet.Applet;
import java.awt.*;

/* Controls, layout, focus, pictures. */
public class Form extends Applet {
    TextField a = new TextField("20", 6); Label out = new Label("nothing yet"); Checkbox box = new Checkbox("Double"); Image im;
    public void init() {
        setLayout(new BorderLayout());
        Panel p = new Panel(); p.setLayout(new GridLayout(2, 2));
        p.add(new Label("Celsius")); p.add(a); p.add(box); p.add(new Button("Convert"));
        add("North", p); add("South", out);
        im = getImage(getCodeBase(), getParameter("PIC"));
        MediaTracker t = new MediaTracker(this); t.addImage(im, 0);
        try { t.waitForAll(); } catch (InterruptedException e) {}
        System.out.println("image " + im.getWidth(this) + "x" + im.getHeight(this));
    }
    public boolean action(Event e, Object what) {
        System.out.println("action " + what);
        try {
            double c = Double.valueOf(a.getText().trim()).doubleValue() * (box.getState() ? 2 : 1);
            out.setText((c * 9 / 5 + 32) + " F");
        } catch (NumberFormatException x) { out.setText("Not a number"); }
        showStatus("Result: " + out.getText());
        return true;
    }
    public boolean mouseUp(Event e, int x, int y) { if (y < 100) return false; System.out.println("up " + x + "," + y); try { getAppletContext().showDocument(new java.net.URL(getDocumentBase(), getParameter("GO"))); } catch (java.net.MalformedURLException q) { System.out.println(q); } return true; }
    public void paint(Graphics g) {
        g.drawImage(im, 5, 90, 40, 20, this);
        g.setColor(Color.red); g.fillArc(60, 85, 40, 40, 30, 300); g.setColor(Color.blue); g.drawArc(110, 85, 40, 40, 0, 90);
        int[] x = {160, 200, 180}, y = {120, 120, 85}; g.fillPolygon(x, y, 3); g.setColor(Color.black); g.drawPolygon(x, y, 3);
        g.drawRoundRect(210, 85, 40, 35, 12, 12); g.draw3DRect(255, 85, 20, 20, true); g.drawRect(255, 110, 10, 10); g.drawLine(5, 125, 275, 130);
        g.clipRect(60, 85, 10, 10); g.setXORMode(Color.white); g.fillRect(0, 0, 500, 500);
    }
}
