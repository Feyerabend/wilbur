package java.awt;

public class Checkbox extends Component {
    private String label;
    private boolean state;
    public Checkbox() { this(""); }
    public Checkbox(String s) { label = s; }
    public String getLabel() { return label; }
    public boolean getState() { return state; }
    public void setState(boolean b) { state = b; repaint(); }
    public Dimension preferredSize() { FontMetrics m = getFontMetrics(getFont()); return new Dimension(m.stringWidth(label) + 24, m.getHeight() + 6); }
    public void paint(Graphics g) {
        FontMetrics m = g.getFontMetrics();
        int t = (height - 12) / 2;
        g.setColor(Color.white); g.fillRect(3, t, 12, 12);
        g.setColor(Color.lightGray); g.draw3DRect(3, t, 12, 12, false);
        g.setColor(getForeground());
        if (state) for (int i = 0; i < 2; i++) { g.drawLine(6, t + 5 + i, 8, t + 8 + i); g.drawLine(8, t + 8 + i, 12, t + 3 + i); }
        g.drawString(label, 20, (height + m.getAscent() - m.getDescent()) / 2);
    }
    public boolean handleEvent(Event e) {
        if (e.id == Event.MOUSE_DOWN && enabled) { setState(!state); postEvent(new Event(this, Event.ACTION_EVENT, new Boolean(state))); return true; }
        return super.handleEvent(e);
    }
}
