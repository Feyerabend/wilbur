package java.awt;

public abstract class Container extends Component {
    Component[] kids = new Component[4];
    int count;
    LayoutManager manager;
    Container() {}
    public int countComponents() { return count; }
    public Component getComponent(int i) { if (i < 0 || i >= count) throw new ArrayIndexOutOfBoundsException(i); return kids[i]; }
    public Component[] getComponents() { Component[] a = new Component[count]; System.arraycopy(kids, 0, a, 0, count); return a; }
    public Component add(Component c) { return add(c, -1); }
    public Component add(String where, Component c) { add(c, -1); if (manager != null) manager.addLayoutComponent(where, c); return c; }
    public Component add(Component c, int at) {
        for (Container p = this; p != null; p = p.parent) if (p == c) throw new IllegalArgumentException("adding a container to itself");
        if (c.parent != null) c.parent.remove(c);
        if (at < 0 || at > count) at = count;
        if (count == kids.length) { Component[] a = new Component[count * 2]; System.arraycopy(kids, 0, a, 0, count); kids = a; }
        System.arraycopy(kids, at, kids, at + 1, count - at);
        kids[at] = c; count++; c.parent = this;
        repaint();
        return c;
    }
    public void remove(Component c) {
        for (int i = 0; i < count; i++) if (kids[i] == c) {
            System.arraycopy(kids, i + 1, kids, i, count - i - 1);
            kids[--count] = null; c.parent = null;
            if (manager != null) manager.removeLayoutComponent(c);
            repaint();
            return;
        }
    }
    public void removeAll() { while (count > 0) remove(kids[count - 1]); }
    public LayoutManager getLayout() { return manager; }
    public void setLayout(LayoutManager m) { manager = m; }
    public Insets insets() { return new Insets(0, 0, 0, 0); }
    public void layout() { if (manager != null) manager.layoutContainer(this); for (int i = 0; i < count; i++) kids[i].layout(); }
    public void reshape(int x, int y, int w, int h) { super.reshape(x, y, w, h); layout(); }
    public Dimension preferredSize() { return manager != null ? manager.preferredLayoutSize(this) : size(); }
    public Component locate(int a, int b) {
        if (!inside(a, b)) return null;
        for (int i = 0; i < count; i++) { Component c = kids[i]; if (c.visible && c.inside(a - c.x, b - c.y)) return c; }
        return this;
    }
}
