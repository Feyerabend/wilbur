package java.awt;

public class Polygon {
    public int npoints;
    public int[] xpoints = new int[8], ypoints = new int[8];
    public Polygon() {}
    public Polygon(int[] x, int[] y, int n) { for (int i = 0; i < n; i++) addPoint(x[i], y[i]); }
    public void addPoint(int x, int y) {
        if (npoints == xpoints.length) {
            int[] a = new int[npoints * 2], b = new int[npoints * 2];
            System.arraycopy(xpoints, 0, a, 0, npoints); System.arraycopy(ypoints, 0, b, 0, npoints);
            xpoints = a; ypoints = b;
        }
        xpoints[npoints] = x; ypoints[npoints++] = y;
    }
    public Rectangle getBoundingBox() {
        if (npoints == 0) return new Rectangle();
        int a = xpoints[0], b = ypoints[0], c = a, d = b;
        for (int i = 1; i < npoints; i++) {
            a = Math.min(a, xpoints[i]); c = Math.max(c, xpoints[i]);
            b = Math.min(b, ypoints[i]); d = Math.max(d, ypoints[i]);
        }
        return new Rectangle(a, b, c - a, d - b);
    }
    public boolean inside(int x, int y) {
        boolean in = false;
        for (int i = 0, j = npoints - 1; i < npoints; j = i++)
            if (ypoints[i] > y != ypoints[j] > y &&
                x < (double) (xpoints[j] - xpoints[i]) * (y - ypoints[i]) / (ypoints[j] - ypoints[i]) + xpoints[i]) in = !in;
        return in;
    }
}
