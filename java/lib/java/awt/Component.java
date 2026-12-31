package java.awt;

public abstract class Component implements java.awt.image.ImageObserver {
    int x, y, width, height;
    Container parent;
    Color fore, back;
    Font font;
    boolean visible = true, enabled = true, dirty;
    Component() {}
    public Container getParent() { return parent; }
    public boolean isVisible() { return visible; }
    public boolean isShowing() { return visible; }
    public boolean isEnabled() { return enabled; }
    public Point location() { return new Point(x, y); }
    public Dimension size() { return new Dimension(width, height); }
    public Rectangle bounds() { return new Rectangle(x, y, width, height); }
    public void move(int x, int y) { reshape(x, y, width, height); }
    public void resize(int w, int h) { reshape(x, y, w, h); }
    public void resize(Dimension d) { resize(d.width, d.height); }
    public void reshape(int x, int y, int w, int h) { this.x = x; this.y = y; width = w; height = h; redo(); }
    void redo() { if (parent != null) parent.repaint(); else repaint(); }
    public void enable() { enabled = true; repaint(); }
    public void enable(boolean b) { enabled = b; repaint(); }
    public void disable() { enabled = false; repaint(); }
    public void show() { visible = true; redo(); }
    public void show(boolean b) { if (b) show(); else hide(); }
    public void hide() { visible = false; redo(); }
    public Color getForeground() { return fore != null ? fore : parent != null ? parent.getForeground() : Color.black; }
    public Color getBackground() { return back != null ? back : parent != null ? parent.getBackground() : Color.lightGray; }
    public Font getFont() { return font != null ? font : parent != null ? parent.getFont() : new Font("Dialog", Font.PLAIN, 12); }
    public void setForeground(Color c) { fore = c; repaint(); }
    public void setBackground(Color c) { back = c; repaint(); }
    public void setFont(Font f) { font = f; repaint(); }
    public FontMetrics getFontMetrics(Font f) { return new FontMetrics(f); }
    public Dimension preferredSize() { return size(); }
    public Dimension minimumSize() { return preferredSize(); }
    public void layout() {}
    public void validate() { layout(); }
    public void invalidate() {}
    public Graphics getGraphics() {
        int a = 0, b = 0;
        for (Component c = this; c.parent != null; c = c.parent) { a += c.x; b += c.y; }
        if (Peer.screen == null) return null;
        Graphics g = new Graphics(Peer.screen, a, b, width, height);
        g.setColor(getForeground());
        g.setFont(getFont());
        return g;
    }
    public void paint(Graphics g) {}
    public void paintAll(Graphics g) { paint(g); }
    public void update(Graphics g) {
        g.setColor(getBackground()); g.fillRect(0, 0, width, height);
        g.setColor(getForeground()); paint(g);
    }
    public void repaint() { dirty = true; Peer.wake(); }
    public void repaint(long ms) { repaint(); }
    public void repaint(int x, int y, int w, int h) { repaint(); }
    public void repaint(long ms, int x, int y, int w, int h) { repaint(); }
    public Image createImage(int w, int h) { return Image.create(w, h); }
    public boolean imageUpdate(Image i, int flags, int x, int y, int w, int h) { return false; }
    public boolean prepareImage(Image i, java.awt.image.ImageObserver o) { return i.state() == 1; }
    public int checkImage(Image i, java.awt.image.ImageObserver o) { return i.state() == 1 ? ALLBITS : i.state() == 2 ? ERROR : 0; }
    public boolean inside(int a, int b) { return a >= 0 && a < width && b >= 0 && b < height; }
    public Component locate(int a, int b) { return inside(a, b) ? this : null; }
    public void deliverEvent(Event e) { postEvent(e); }
    public boolean postEvent(Event e) {
        if (handleEvent(e)) return true;
        if (parent == null) return false;
        e.translate(x, y);
        return parent.postEvent(e);
    }
    public boolean handleEvent(Event e) {
        switch (e.id) {
        case Event.MOUSE_ENTER: return mouseEnter(e, e.x, e.y);
        case Event.MOUSE_EXIT: return mouseExit(e, e.x, e.y);
        case Event.MOUSE_MOVE: return mouseMove(e, e.x, e.y);
        case Event.MOUSE_DOWN: return mouseDown(e, e.x, e.y);
        case Event.MOUSE_DRAG: return mouseDrag(e, e.x, e.y);
        case Event.MOUSE_UP: return mouseUp(e, e.x, e.y);
        case Event.KEY_PRESS: case Event.KEY_ACTION: return keyDown(e, e.key);
        case Event.KEY_RELEASE: case Event.KEY_ACTION_RELEASE: return keyUp(e, e.key);
        case Event.ACTION_EVENT: return action(e, e.arg);
        case Event.GOT_FOCUS: return gotFocus(e, e.arg);
        case Event.LOST_FOCUS: return lostFocus(e, e.arg);
        }
        return false;
    }
    public boolean mouseDown(Event e, int x, int y) { return false; }
    public boolean mouseDrag(Event e, int x, int y) { return false; }
    public boolean mouseUp(Event e, int x, int y) { return false; }
    public boolean mouseMove(Event e, int x, int y) { return false; }
    public boolean mouseEnter(Event e, int x, int y) { return false; }
    public boolean mouseExit(Event e, int x, int y) { return false; }
    public boolean keyDown(Event e, int key) { return false; }
    public boolean keyUp(Event e, int key) { return false; }
    public boolean action(Event e, Object what) { return false; }
    public boolean gotFocus(Event e, Object what) { return false; }
    public boolean lostFocus(Event e, Object what) { return false; }
    public void requestFocus() { Peer.focus(this); }
    public void nextFocus() {}
    public String toString() { return getClass().getName() + "[" + x + "," + y + "," + width + "x" + height + "]"; }
}
