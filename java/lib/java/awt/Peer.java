package java.awt;

/* Wilbur's own: what the browser calls. It runs on one thread, as AWT did. */
public final class Peer {
    static Image screen;
    private static java.applet.Applet applet;
    private static Component focus, over, grab;
    private Peer() {}
    static native void wake();
    private static native void show(Image im);
    static void start(String name, int w, int h) throws Exception {
        screen = Image.create(w, h);
        show(screen);
        Graphics g = screen.getGraphics();
        g.setColor(Color.lightGray); g.fillRect(0, 0, w, h);
        applet = (java.applet.Applet) Class.forName(name).newInstance();
        applet.reshape(0, 0, w, h);
        applet.init();
        applet.validate();
        applet.start();
        applet.repaint();
    }
    static void paint() { if (applet != null) paint(applet, false); }
    private static void paint(Component c, boolean all) {
        if (!c.visible) return;
        if (c.dirty || all) {
            c.dirty = false; all = true;
            c.update(c.getGraphics());
        }
        if (c instanceof Container) {
            Container p = (Container) c;
            for (int i = 0; i < p.count; i++) paint(p.kids[i], all);
        }
    }
    static void focus(Component c) {
        if (c == focus) return;
        Component old = focus;
        focus = c;
        if (old != null) old.postEvent(new Event(old, Event.LOST_FOCUS, null));
        if (c != null) c.postEvent(new Event(c, Event.GOT_FOCUS, null));
    }
    private static Component find(int x, int y) {
        Component c = applet;
        for (;;) {
            Component k = c.locate(x, y);
            if (k == null || k == c) return k;
            x -= k.x; y -= k.y; c = k;
        }
    }
    private static boolean send(Component c, int id, int x, int y, int key, int mods, int clicks) {
        for (Component p = c; p.parent != null; p = p.parent) { x -= p.x; y -= p.y; }
        Event e = new Event(c, System.currentTimeMillis(), id, x, y, key, mods);
        e.clickCount = clicks;
        return c.postEvent(e);
    }
    static void event(int id, int x, int y, int key, int mods, int clicks) {
        if (applet == null) return;
        if (id == Event.LOST_FOCUS) { focus(null); return; }
        if (id == Event.GOT_FOCUS) { if (focus == null) focus(applet); return; }
        if (id < 500) { if (focus == null) focus = applet; send(focus, id, x, y, key, mods, 0); return; }
        Component c = find(x, y);
        if (id == Event.MOUSE_DRAG || id == Event.MOUSE_UP) { if (grab != null) c = grab; }
        else if (c != over) {
            if (over != null) send(over, Event.MOUSE_EXIT, x, y, 0, mods, 0);
            over = c;
            if (c != null) send(c, Event.MOUSE_ENTER, x, y, 0, mods, 0);
        }
        if (id == Event.MOUSE_DOWN) { grab = c; if (c != null && !(c instanceof Button) && !(c instanceof Checkbox)) focus(c); }
        if (id == Event.MOUSE_UP) grab = null;
        if (c != null && id != Event.MOUSE_EXIT) send(c, id, x, y, key, mods, clicks);
    }
}
