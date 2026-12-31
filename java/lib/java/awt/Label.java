package java.awt;

public class Label extends Component {
    public static final int LEFT = 0, CENTER = 1, RIGHT = 2;
    private String text;
    private int align;
    public Label() { this(""); }
    public Label(String s) { this(s, LEFT); }
    public Label(String s, int align) { text = s; this.align = align; }
    public String getText() { return text; }
    public void setText(String s) { text = s; repaint(); }
    public void setAlignment(int a) { align = a; repaint(); }
    public Dimension preferredSize() { FontMetrics m = getFontMetrics(getFont()); return new Dimension(m.stringWidth(text) + 8, m.getHeight() + 6); }
    public void paint(Graphics g) {
        FontMetrics m = g.getFontMetrics();
        int w = m.stringWidth(text);
        g.drawString(text, align == LEFT ? 4 : align == CENTER ? (width - w) / 2 : width - w - 4, (height + m.getAscent() - m.getDescent()) / 2);
    }
}
