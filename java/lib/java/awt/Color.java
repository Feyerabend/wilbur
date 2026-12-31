package java.awt;

public final class Color {
    public static final Color white = new Color(255, 255, 255), lightGray = new Color(192, 192, 192), gray = new Color(128, 128, 128),
        darkGray = new Color(64, 64, 64), black = new Color(0, 0, 0), red = new Color(255, 0, 0), pink = new Color(255, 175, 175),
        orange = new Color(255, 200, 0), yellow = new Color(255, 255, 0), green = new Color(0, 255, 0), magenta = new Color(255, 0, 255),
        cyan = new Color(0, 255, 255), blue = new Color(0, 0, 255);
    private int v;
    public Color(int r, int g, int b) { v = (r & 255) << 16 | (g & 255) << 8 | b & 255; }
    public Color(int rgb) { v = rgb & 0xffffff; }
    public Color(float r, float g, float b) { this((int) (r * 255), (int) (g * 255), (int) (b * 255)); }
    public int getRed() { return v >> 16 & 255; }
    public int getGreen() { return v >> 8 & 255; }
    public int getBlue() { return v & 255; }
    public int getRGB() { return v | 0xff000000; }
    public Color brighter() { return new Color(up(getRed()), up(getGreen()), up(getBlue())); }
    public Color darker() { return new Color((int) (getRed() * 0.7), (int) (getGreen() * 0.7), (int) (getBlue() * 0.7)); }
    private static int up(int c) { return Math.min((int) (c / 0.7), 255); }
    public int hashCode() { return v; }
    public boolean equals(Object o) { return o instanceof Color && ((Color) o).v == v; }
    public String toString() { return "java.awt.Color[r=" + getRed() + ",g=" + getGreen() + ",b=" + getBlue() + "]"; }
    public static int HSBtoRGB(float h, float s, float b) {
        float f = (h - (float) Math.floor(h)) * 6;
        int k = (int) f;
        f -= k;
        float p = b * (1 - s), q = b * (1 - s * f), t = b * (1 - s * (1 - f)), r = 0, g = 0, l = 0;
        switch (k) {
        case 0: r = b; g = t; l = p; break;
        case 1: r = q; g = b; l = p; break;
        case 2: r = p; g = b; l = t; break;
        case 3: r = p; g = q; l = b; break;
        case 4: r = t; g = p; l = b; break;
        default: r = b; g = p; l = q;
        }
        return 0xff000000 | (int) (r * 255 + 0.5) << 16 | (int) (g * 255 + 0.5) << 8 | (int) (l * 255 + 0.5);
    }
    public static Color getHSBColor(float h, float s, float b) { return new Color(HSBtoRGB(h, s, b)); }
}
