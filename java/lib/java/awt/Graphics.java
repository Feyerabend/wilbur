package java.awt;

public class Graphics {
    private Color color = Color.black;
    private Font font;
    private Graphics() {}
    Graphics(Image im, int x, int y, int w, int h) { init(im, x, y, w, h); setFont(new Font("Dialog", Font.PLAIN, 12)); }
    private native void init(Image im, int x, int y, int w, int h);
    private native void copy(Graphics g);
    private native void rgb(int c);
    private native void face(int size, int flags);
    private native void poly(int[] x, int[] y, int n, boolean fill);
    private native void arc(int x, int y, int w, int h, int from, int sweep, boolean fill);
    private native void image(Image im, int x, int y, int w, int h);
    public void setPaintMode() {}
    public void setXORMode(Color c) {}          // draws as usual
    public native void translate(int x, int y);
    public native void clipRect(int x, int y, int w, int h);
    public native void drawLine(int x1, int y1, int x2, int y2);
    public native void fillRect(int x, int y, int w, int h);
    public native void drawString(String s, int x, int y);
    public native void copyArea(int x, int y, int w, int h, int dx, int dy);
    private native int clip(int which);
    public Graphics create() { Graphics g = new Graphics(); g.copy(this); g.color = color; g.font = font; return g; }
    public Graphics create(int x, int y, int w, int h) { Graphics g = create(); g.translate(x, y); g.clipRect(0, 0, w, h); return g; }
    public void dispose() {}
    public Color getColor() { return color; }
    public void setColor(Color c) { if (c != null) { color = c; rgb(c.getRGB()); } }
    public Font getFont() { return font; }
    public void setFont(Font f) { if (f != null) { font = f; face(f.size, f.flags()); } }
    public FontMetrics getFontMetrics() { return new FontMetrics(font); }
    public FontMetrics getFontMetrics(Font f) { return new FontMetrics(f); }
    public Rectangle getClipRect() { return new Rectangle(clip(0), clip(1), clip(2), clip(3)); }
    public void clearRect(int x, int y, int w, int h) { rgb(0xc0c0c0); fillRect(x, y, w, h); rgb(color.getRGB()); }
    public void drawRect(int x, int y, int w, int h) {
        fillRect(x, y, w + 1, 1); fillRect(x, y + h, w + 1, 1); fillRect(x, y, 1, h); fillRect(x + w, y, 1, h);
    }
    public void draw3DRect(int x, int y, int w, int h, boolean up) {
        Color c = color, a = up ? c.brighter() : c.darker(), b = up ? c.darker() : c.brighter();
        rgb(a.getRGB()); fillRect(x, y, w, 1); fillRect(x, y, 1, h);
        rgb(b.getRGB()); fillRect(x, y + h, w + 1, 1); fillRect(x + w, y, 1, h);
        rgb(c.getRGB());
    }
    public void fill3DRect(int x, int y, int w, int h, boolean up) { fillRect(x, y, w, h); draw3DRect(x, y, w - 1, h - 1, up); }
    public void drawOval(int x, int y, int w, int h) { arc(x, y, w, h, 0, 360, false); }
    public void fillOval(int x, int y, int w, int h) { arc(x, y, w, h, 0, 360, true); }
    public void drawArc(int x, int y, int w, int h, int a, int s) { arc(x, y, w, h, a, s, false); }
    public void fillArc(int x, int y, int w, int h, int a, int s) { arc(x, y, w, h, a, s, true); }
    public void fillRoundRect(int x, int y, int w, int h, int aw, int ah) {
        aw = Math.min(aw, w); ah = Math.min(ah, h);
        fillRect(x + aw / 2, y, w - aw, h); fillRect(x, y + ah / 2, w, h - ah);
        fillArc(x, y, aw, ah, 90, 90); fillArc(x + w - aw, y, aw, ah, 0, 90);
        fillArc(x, y + h - ah, aw, ah, 180, 90); fillArc(x + w - aw, y + h - ah, aw, ah, 270, 90);
    }
    public void drawRoundRect(int x, int y, int w, int h, int aw, int ah) {
        aw = Math.min(aw, w); ah = Math.min(ah, h);
        fillRect(x + aw / 2, y, w - aw, 1); fillRect(x + aw / 2, y + h, w - aw, 1);
        fillRect(x, y + ah / 2, 1, h - ah); fillRect(x + w, y + ah / 2, 1, h - ah);
        drawArc(x, y, aw, ah, 90, 90); drawArc(x + w - aw, y, aw, ah, 0, 90);
        drawArc(x, y + h - ah, aw, ah, 180, 90); drawArc(x + w - aw, y + h - ah, aw, ah, 270, 90);
    }
    public void drawPolygon(int[] x, int[] y, int n) { poly(x, y, n, false); }
    public void fillPolygon(int[] x, int[] y, int n) { poly(x, y, n, true); }
    public void drawPolygon(Polygon p) { poly(p.xpoints, p.ypoints, p.npoints, false); }
    public void fillPolygon(Polygon p) { poly(p.xpoints, p.ypoints, p.npoints, true); }
    public void drawChars(char[] c, int off, int n, int x, int y) { drawString(new String(c, off, n), x, y); }
    public boolean drawImage(Image i, int x, int y, java.awt.image.ImageObserver o) { return i != null && drawImage(i, x, y, i.w(), i.h(), o); }
    public boolean drawImage(Image i, int x, int y, int w, int h, java.awt.image.ImageObserver o) {
        if (i == null || i.state() != 1) return false;
        image(i, x, y, w, h);
        return true;
    }
    public boolean drawImage(Image i, int x, int y, Color c, java.awt.image.ImageObserver o) {
        if (i != null && i.state() == 1) { rgb(c.getRGB()); fillRect(x, y, i.w(), i.h()); rgb(color.getRGB()); }
        return drawImage(i, x, y, o);
    }
}
