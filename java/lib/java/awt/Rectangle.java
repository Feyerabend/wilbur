package java.awt;

public class Rectangle {
    public int x, y, width, height;
    public Rectangle() {}
    public Rectangle(int w, int h) { this(0, 0, w, h); }
    public Rectangle(int x, int y, int w, int h) { reshape(x, y, w, h); }
    public void reshape(int x, int y, int w, int h) { this.x = x; this.y = y; width = w; height = h; }
    public void move(int x, int y) { this.x = x; this.y = y; }
    public void translate(int dx, int dy) { x += dx; y += dy; }
    public void resize(int w, int h) { width = w; height = h; }
    public void grow(int h, int v) { x -= h; y -= v; width += 2 * h; height += 2 * v; }
    public boolean isEmpty() { return width <= 0 || height <= 0; }
    public boolean inside(int a, int b) { return a >= x && a < x + width && b >= y && b < y + height; }
    public boolean intersects(Rectangle r) { return r.x < x + width && r.x + r.width > x && r.y < y + height && r.y + r.height > y; }
    public Rectangle intersection(Rectangle r) {
        int a = Math.max(x, r.x), b = Math.max(y, r.y);
        return new Rectangle(a, b, Math.min(x + width, r.x + r.width) - a, Math.min(y + height, r.y + r.height) - b);
    }
    public Rectangle union(Rectangle r) {
        int a = Math.min(x, r.x), b = Math.min(y, r.y);
        return new Rectangle(a, b, Math.max(x + width, r.x + r.width) - a, Math.max(y + height, r.y + r.height) - b);
    }
    public boolean equals(Object o) {
        if (!(o instanceof Rectangle)) return false;
        Rectangle r = (Rectangle) o;
        return r.x == x && r.y == y && r.width == width && r.height == height;
    }
    public int hashCode() { return x + 31 * (y + 31 * (width + 31 * height)); }
    public String toString() { return "java.awt.Rectangle[x=" + x + ",y=" + y + ",width=" + width + ",height=" + height + "]"; }
}
