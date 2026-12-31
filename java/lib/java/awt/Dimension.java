package java.awt;

public class Dimension {
    public int width, height;
    public Dimension() {}
    public Dimension(Dimension d) { this(d.width, d.height); }
    public Dimension(int w, int h) { width = w; height = h; }
    public String toString() { return "java.awt.Dimension[width=" + width + ",height=" + height + "]"; }
}
