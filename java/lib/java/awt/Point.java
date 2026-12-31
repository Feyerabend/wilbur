package java.awt;

public class Point {
    public int x, y;
    public Point(int x, int y) { this.x = x; this.y = y; }
    public void move(int x, int y) { this.x = x; this.y = y; }
    public void translate(int dx, int dy) { x += dx; y += dy; }
    public int hashCode() { return x ^ y * 31; }
    public boolean equals(Object o) { return o instanceof Point && ((Point) o).x == x && ((Point) o).y == y; }
    public String toString() { return "java.awt.Point[x=" + x + ",y=" + y + "]"; }
}
