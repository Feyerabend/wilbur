package java.awt;

public class Font {
    public static final int PLAIN = 0, BOLD = 1, ITALIC = 2;
    protected String name;
    protected int style, size;
    public Font(String name, int style, int size) { this.name = name; this.style = style; this.size = size; }
    int flags() { return style & 3 | (name.startsWith("Courier") ? 4 : name.startsWith("Times") ? 0 : 8); }
    public String getName() { return name; }
    public String getFamily() { return name; }
    public int getStyle() { return style; }
    public int getSize() { return size; }
    public boolean isPlain() { return style == 0; }
    public boolean isBold() { return (style & BOLD) != 0; }
    public boolean isItalic() { return (style & ITALIC) != 0; }
    public boolean equals(Object o) { return o instanceof Font && ((Font) o).name.equals(name) && ((Font) o).style == style && ((Font) o).size == size; }
    public int hashCode() { return name.hashCode() ^ style ^ size << 4; }
    public String toString() { return "java.awt.Font[family=" + name + ",name=" + name + ",style=" + style + ",size=" + size + "]"; }
}
