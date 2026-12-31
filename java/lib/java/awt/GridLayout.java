package java.awt;

public class GridLayout implements LayoutManager {
    private int rows, cols, h, v;
    public GridLayout(int rows, int cols) { this(rows, cols, 0, 0); }
    public GridLayout(int rows, int cols, int h, int v) { this.rows = rows; this.cols = cols; this.h = h; this.v = v; }
    private int columns(Container p) { return rows > 0 ? Math.max(1, (p.count + rows - 1) / rows) : Math.max(1, cols); }
    private int rows(Container p) { int c = columns(p); return rows > 0 ? rows : Math.max(1, (p.count + c - 1) / c); }
    public void addLayoutComponent(String s, Component c) {}
    public void removeLayoutComponent(Component c) {}
    public Dimension minimumLayoutSize(Container p) { return preferredLayoutSize(p); }
    public Dimension preferredLayoutSize(Container p) {
        int w = 0, t = 0, c = columns(p), r = rows(p);
        for (int i = 0; i < p.count; i++) { Dimension d = p.kids[i].preferredSize(); w = Math.max(w, d.width); t = Math.max(t, d.height); }
        Insets n = p.insets();
        return new Dimension(w * c + h * (c - 1) + n.left + n.right, t * r + v * (r - 1) + n.top + n.bottom);
    }
    public void layoutContainer(Container p) {
        Insets n = p.insets();
        int c = columns(p), r = rows(p), w = (p.width - n.left - n.right - h * (c - 1)) / c, t = (p.height - n.top - n.bottom - v * (r - 1)) / r;
        for (int i = 0; i < p.count; i++) p.kids[i].reshape(n.left + i % c * (w + h), n.top + i / c * (t + v), w, t);
    }
}
