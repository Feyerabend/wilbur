package java.lang;

public final class Character {
    public static final int MIN_RADIX = 2, MAX_RADIX = 36;
    private char v;
    public Character(char c) { v = c; }
    public char charValue() { return v; }
    public int hashCode() { return v; }
    public boolean equals(Object o) { return o instanceof Character && ((Character) o).v == v; }
    public String toString() { return String.valueOf(v); }
    public static Character valueOf(char c) { return new Character(c); }
    public static boolean isDigit(char c) { return c >= '0' && c <= '9'; }
    public static boolean isLowerCase(char c) { return c >= 'a' && c <= 'z' || c >= 0xdf && c <= 0xff && c != 0xf7; }
    public static boolean isUpperCase(char c) { return c >= 'A' && c <= 'Z' || c >= 0xc0 && c <= 0xde && c != 0xd7; }
    public static boolean isLetter(char c) { return isLowerCase(c) || isUpperCase(c) || c > 0xff; }
    public static boolean isLetterOrDigit(char c) { return isDigit(c) || isLetter(c); }
    public static boolean isSpace(char c) { return c == ' ' || c >= 9 && c <= 13; }
    public static char toLowerCase(char c) { return isUpperCase(c) ? (char) (c + 32) : c; }
    public static char toUpperCase(char c) { return isLowerCase(c) && c != 0xdf && c != 0xff ? (char) (c - 32) : c; }
    public static int digit(char c, int radix) {
        int d = isDigit(c) ? c - '0' : c >= 'a' && c <= 'z' ? c - 'a' + 10 : c >= 'A' && c <= 'Z' ? c - 'A' + 10 : -1;
        return d < radix ? d : -1;
    }
    public static char forDigit(int d, int radix) { return d < 0 || d >= radix ? 0 : (char) (d < 10 ? '0' + d : 'a' + d - 10); }
}
