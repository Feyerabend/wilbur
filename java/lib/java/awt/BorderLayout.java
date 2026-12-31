package java.awt;

public class BorderLayout implements LayoutManager {
    private int h, v;
    private Component north, south, east, west, center;
    public BorderLayout() {}
    public BorderLayout(int h, int v) { this.h = h; this.v = v; }
    public void addLayoutComponent(String s, Component c) {
        if (s.equals("North")) north = c; else if (s.equals("South")) south = c; else if (s.equals("East")) east = c;
        else if (s.equals("West")) west = c; else center = c;
    }
    public void removeLayoutComponent(Component c) {
        if (c == north) north = null; if (c == south) south = null; if (c == east) east = null; if (c == west) west = null; if (c == center) center = null;
    }
    private static Dimension of(Component c) { return c == null || !c.visible ? new Dimension(0, 0) : c.preferredSize(); }
    public Dimension minimumLayoutSize(Container p) { return preferredLayoutSize(p); }
    public Dimension preferredLayoutSize(Container p) {
        Dimension a = of(north), b = of(south), c = of(east), d = of(west), e = of(center);
        Insets n = p.insets();
        return new Dimension(Math.max(Math.max(a.width, b.width), c.width + d.width + e.width + 2 * h) + n.left + n.right,
            a.height + b.height + Math.max(e.height, Math.max(c.height, d.height)) + 2 * v + n.top + n.bottom);
    }
    public void layoutContainer(Container p) {
        Insets n = p.insets();
        int l = n.left, t = n.top, r = p.width - n.right, b = p.height - n.bottom, k;
        if (north != null) { k = of(north).height; north.reshape(l, t, r - l, k); t += k + v; }
        if (south != null) { k = of(south).height; south.reshape(l, b - k, r - l, k); b -= k + v; }
        if (east != null) { k = of(east).width; east.reshape(r - k, t, k, b - t); r -= k + h; }
        if (west != null) { k = of(west).width; west.reshape(l, t, k, b - t); l += k + h; }
        if (center != null) center.reshape(l, t, r - l, b - t);
    }
}
