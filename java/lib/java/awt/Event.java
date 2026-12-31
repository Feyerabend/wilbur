package java.awt;

public class Event {
    public static final int SHIFT_MASK = 1, CTRL_MASK = 2, META_MASK = 4, ALT_MASK = 8;
    public static final int HOME = 1000, END = 1001, PGUP = 1002, PGDN = 1003, UP = 1004, DOWN = 1005, LEFT = 1006, RIGHT = 1007;
    public static final int KEY_PRESS = 401, KEY_RELEASE = 402, KEY_ACTION = 403, KEY_ACTION_RELEASE = 404;
    public static final int MOUSE_DOWN = 501, MOUSE_UP = 502, MOUSE_MOVE = 503, MOUSE_ENTER = 504, MOUSE_EXIT = 505, MOUSE_DRAG = 506;
    public static final int ACTION_EVENT = 1001, GOT_FOCUS = 1004, LOST_FOCUS = 1005;
    public Object target, arg;
    public long when;
    public int id, x, y, key, modifiers, clickCount;
    public Event evt;
    public Event(Object target, long when, int id, int x, int y, int key, int mods, Object arg) {
        this.target = target; this.when = when; this.id = id; this.x = x; this.y = y; this.key = key; modifiers = mods; this.arg = arg;
    }
    public Event(Object target, long when, int id, int x, int y, int key, int mods) { this(target, when, id, x, y, key, mods, null); }
    public Event(Object target, int id, Object arg) { this(target, System.currentTimeMillis(), id, 0, 0, 0, 0, arg); }
    public void translate(int dx, int dy) { x += dx; y += dy; }
    public boolean shiftDown() { return (modifiers & SHIFT_MASK) != 0; }
    public boolean controlDown() { return (modifiers & CTRL_MASK) != 0; }
    public boolean metaDown() { return (modifiers & META_MASK) != 0; }
    public String toString() { return "java.awt.Event[id=" + id + ",x=" + x + ",y=" + y + ",key=" + key + "]"; }
}
