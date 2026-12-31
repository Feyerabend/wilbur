package java.awt;

public class Image {
    Image() {}
    private native void alloc(int w, int h);
    private native void load(String url);
    private native int get(int which);
    public static Image create(int w, int h) { Image i = new Image(); i.alloc(w, h); return i; }
    public static Image fetch(String url) { Image i = new Image(); i.load(url); return i; }
    /* 0 loading, 1 here, 2 failed */
    int state() { return get(0); }
    int w() { return get(1); }
    int h() { return get(2); }
    public int getWidth(java.awt.image.ImageObserver o) { return w(); }
    public int getHeight(java.awt.image.ImageObserver o) { return h(); }
    public Graphics getGraphics() { return new Graphics(this, 0, 0, w(), h()); }
    public void flush() {}
}
