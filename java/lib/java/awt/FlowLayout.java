package java.awt;

public class FlowLayout implements LayoutManager {
    public static final int LEFT = 0, CENTER = 1, RIGHT = 2;
    private int align, h, v;
    public FlowLayout() { this(CENTER, 5, 5); }
    public FlowLayout(int align) { this(align, 5, 5); }
    public FlowLayout(int align, int h, int v) { this.align = align; this.h = h; this.v = v; }
    public void addLayoutComponent(String s, Component c) {}
    public void removeLayoutComponent(Component c) {}
    public Dimension minimumLayoutSize(Container p) { return preferredLayoutSize(p); }
    public Dimension preferredLayoutSize(Container p) {
        int w = h, t = 0;
        for (int i = 0; i < p.count; i++) if (p.kids[i].visible) { Dimension d = p.kids[i].preferredSize(); w += d.width + h; t = Math.max(t, d.height); }
        Insets n = p.insets();
        return new Dimension(w + n.left + n.right, t + 2 * v + n.top + n.bottom);
    }
    public void layoutContainer(Container p) {
        Insets n = p.insets();
        int room = p.width - n.left - n.right, y = n.top + v;
        for (int i = 0; i < p.count; ) {
            int w = h, t = 0, j = i;
            for (; j < p.count; j++) {
                if (!p.kids[j].visible) continue;
                Dimension d = p.kids[j].preferredSize();
                if (w > h && w + d.width + h > room) break;
                w += d.width + h; t = Math.max(t, d.height);
            }
            int x = n.left + h + (align == LEFT ? 0 : align == CENTER ? (room - w) / 2 : room - w);
            for (; i < j; i++) if (p.kids[i].visible) {
                Dimension d = p.kids[i].preferredSize();
                p.kids[i].reshape(x, y + (t - d.height) / 2, d.width, d.height);
                x += d.width + h;
            }
            y += t + v;
        }
    }
}
