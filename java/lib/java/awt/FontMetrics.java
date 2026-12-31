package java.awt;

public class FontMetrics {
    protected Font font;
    FontMetrics(Font f) { font = f; }
    static native int width(int size, int flags, String s);
    static native int height(int size, int flags, int which);
    public Font getFont() { return font; }
    public int getAscent() { return height(font.size, font.flags(), 0); }
    public int getDescent() { return height(font.size, font.flags(), 1); }
    public int getLeading() { return 1; }
    public int getHeight() { return getAscent() + getDescent() + getLeading(); }
    public int getMaxAscent() { return getAscent(); }
    public int getMaxDescent() { return getDescent(); }
    public int stringWidth(String s) { return width(font.size, font.flags(), s); }
    public int charWidth(char c) { return stringWidth(String.valueOf(c)); }
    public int charWidth(int c) { return charWidth((char) c); }
    public int charsWidth(char[] c, int off, int n) { return stringWidth(new String(c, off, n)); }
}
