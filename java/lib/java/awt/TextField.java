package java.awt;

public class TextField extends Component {
    private String text;
    private int cols;
    private boolean editable = true, focus;
    public TextField() { this("", 10); }
    public TextField(int cols) { this("", cols); }
    public TextField(String s) { this(s, s.length()); }
    public TextField(String s, int cols) { text = s; this.cols = cols; }
    public String getText() { return text; }
    public void setText(String s) { text = s == null ? "" : s; repaint(); }
    public void setEditable(boolean b) { editable = b; }
    public Dimension preferredSize() { FontMetrics m = getFontMetrics(getFont()); return new Dimension(m.stringWidth("n") * cols + 10, m.getHeight() + 8); }
    public void paint(Graphics g) {
        FontMetrics m = g.getFontMetrics();
        g.setColor(back != null ? back : Color.white); g.fillRect(0, 0, width, height);
        g.setColor(Color.lightGray); g.draw3DRect(0, 0, width - 1, height - 1, false);
        g.setColor(getForeground());
        g.clipRect(3, 2, width - 6, height - 4);
        int w = m.stringWidth(text), at = Math.min(5, width - 7 - w);
        g.drawString(text, at, (height + m.getAscent() - m.getDescent()) / 2);
        if (focus && editable) g.fillRect(at + w, 4, 1, height - 8);
    }
    public boolean handleEvent(Event e) {
        if (e.id == Event.MOUSE_DOWN) { requestFocus(); return true; }
        if (e.id == Event.GOT_FOCUS || e.id == Event.LOST_FOCUS) { focus = e.id == Event.GOT_FOCUS; repaint(); return true; }
        if (e.id == Event.KEY_PRESS && editable) {
            if (e.key == '\n') { postEvent(new Event(this, Event.ACTION_EVENT, text)); return true; }
            if (parent != null && parent.postEvent(e)) return true;
            if (e.key == 8 || e.key == 127) { if (text.length() > 0) setText(text.substring(0, text.length() - 1)); }
            else if (e.key >= 32) setText(text + (char) e.key);
            return true;
        }
        return super.handleEvent(e);
    }
}
