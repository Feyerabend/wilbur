package java.awt;

public class Button extends Component {
    private String label;
    private boolean down;
    public Button() { this(""); }
    public Button(String s) { label = s; }
    public String getLabel() { return label; }
    public void setLabel(String s) { label = s; repaint(); }
    public Dimension preferredSize() { FontMetrics m = getFontMetrics(getFont()); return new Dimension(m.stringWidth(label) + 18, m.getHeight() + 8); }
    public void paint(Graphics g) {
        FontMetrics m = g.getFontMetrics();
        g.setColor(back != null ? back : Color.lightGray);
        g.fillRect(0, 0, width, height);
        g.draw3DRect(0, 0, width - 1, height - 1, !down);
        g.draw3DRect(1, 1, width - 3, height - 3, !down);
        g.setColor(enabled ? getForeground() : Color.gray);
        int d = down ? 1 : 0;
        g.drawString(label, (width - m.stringWidth(label)) / 2 + d, (height + m.getAscent() - m.getDescent()) / 2 + d);
    }
    public boolean handleEvent(Event e) {
        if (!enabled) return true;
        if (e.id == Event.MOUSE_DOWN) { down = true; repaint(); return true; }
        if (e.id == Event.MOUSE_DRAG) { boolean d = inside(e.x, e.y); if (d != down) { down = d; repaint(); } return true; }
        if (e.id == Event.MOUSE_UP) {
            boolean was = down;
            down = false; repaint();
            if (was) postEvent(new Event(this, Event.ACTION_EVENT, label));
            return true;
        }
        return super.handleEvent(e);
    }
}
