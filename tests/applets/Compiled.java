/* What the compiler has to get right. Cases.txt is what a real Java prints for it; Wilbur runs it as an applet. */
import java.util.*;
interface Form0 { int SIDES = 4; String NAME = "sh" + SIDES; double area() throws Oops; }
class Oops extends Exception { int code; Oops(int c) { super("bad " + c); code = c; } }
abstract class Base implements Form0 {
    static int made; int id = ++made; protected String tag = "t" + id;
    Base() { init(); }
    void init() { tag = tag + "!"; }
    public String toString() { return getClass().getName() + "#" + id + tag; }
}
class Quad extends Base {
    double s = 1.5; final int K = 7;
    Quad(double s) { this.s = s; }
    Quad() { this(3); }
    public double area() throws Oops { if (s < 0) throw new Oops((int) s); return s * s; }
    void init() { super.init(); tag += '?'; tag += 1 + 2; tag += null; }
    private int secret(int x) { return x + K; }
    int peek(Quad o) { return o.secret(1); }
}
class Cases {
    static int sf = 3; static long lf = 1L << 40; static final int C1 = 5 * 3 + (int) 2.9; static final String S = "a" + 1 + 'b' + true + 2L;
    static final char CH = 65; static final double DD = 1.0 / 3; static final float FF = 1.1f; static final long BIG = -9223372036854775808L;
    static int[] tab = {1, 2, 3}; static int[][] tt = {{1}, {2, 3}, {}}; static byte bs[] = {1, -2, 'a'};
    static { for (int i = 0; i < tab.length; i++) tab[i] *= 2; }
    byte b = 10; short sh; char c = 'x'; float f; double d; long l; boolean z; String str;
    static void p(Object o) { System.out.println(o); }
    static void p(String s) { System.out.println(s); }
    static void p(int s) { System.out.println("i" + s); }
    static void p(long s) { System.out.println("l" + s); }
    static void p(double s) { System.out.println("d" + s); }
    static void p(char s) { System.out.println("c" + s); }
    static void p(boolean s) { System.out.println("z" + s); }
    static int fin(int k) {
        int r = 0;
        for (int i = 0; i < 5; i++) {
            try { r += 1; if (i == k) continue; if (i == k + 1) break; if (k == 9) return r; if (k == 8) throw new RuntimeException("x" + r); r += 10; }
            catch (RuntimeException e) { r += 100; p(e.getMessage()); }
            finally { r += 1000; }
        }
        return r;
    }
    static int fin2() { try { return 1; } finally { p("fin2"); } }
    static int fin3() { try { throw new Error("lost"); } finally { return 3; } }
    static long fin4() { long q = 5; try { try { return q; } finally { q = 6; int a = 1, b = 2; q += a + b; } } finally { long w = 99; int x = 5; q += w + x; p(q); } }
    static double fin5(Object o) { synchronized (o) { try { synchronized (Cases.lock()) { return 2.5; } } finally { p("f5"); } } }
    static Object lock() { return "lock"; }
    static void fin6() { int i = 0; while (true) { try { try { i++; if (i < 3) continue; if (i == 5) break; } finally { p(i); } } catch (Exception e) { p("no"); } finally { p("o" + i); } } }
    static int fin7() { for (int i = 0; ; i++) { try { if (i == 3) return i; } finally { if (i == 3) { i = 10; } if (i < 2) continue; } if (i > 9) return -1; } }
    static int sw(int x) { switch (x) { case 1: return 10; case 2: case 3: x += 5; default: x++; break; case -100000: x = 7; case 100: { x *= 2; } } return x; }
    static int sw2(char c) { switch (c) { case 'a': return 1; case 'b': return 2; case 'c': return 3; case 'e': return 5; case 'd': return 4; } return 0; }
    static String cmp(double a, double b) { return "" + (a < b) + (a > b) + (a <= b) + (a >= b) + (a == b) + (a != b) + !(a < b) + !(a > b); }
    static String cmpf(float a, float b) { return "" + (a < b) + (a > b) + (a <= b) + (a >= b) + (a == b) + (a != b); }
    static String cmpl(long a, long b) { return "" + (a < b) + (a > b) + (a <= b) + (a >= b) + (a == b) + (a != b); }
    static int cnt; static int n() { return cnt++; } static boolean t(int i) { cnt += i; return true; } static boolean ff(int i) { cnt += i; return false; }
    static Cases self(Cases x) { cnt++; return x; }
    void ops() {
        b += 300; p(b); sh -= 5; p(sh); c++; p(c); p(c++); p(++c); p(c + 1); f += 1.5; p(f); d = f * 2; d /= 3; p(d); l = Integer.MAX_VALUE; l++; p(l); l <<= 3; p(l); l >>>= 2; l ^= -1; p(l); p(~l);
        z |= true; p(z); z ^= true; p(z); z = !z & true; p(z); int i = 5; i = i++ + ++i; p(i); i -= -200; p(i); i += 40000; p(i); i >>= 1; i >>>= 1; i %= 1000; p(i); i *= 2.5; p(i);
        str += "x"; str += 1.5f; str += 'c'; str += 10L; str += this.z; p(str); int[] a = new int[4]; a[n()] += 5; a[n()]++; int q = a[n()]-- + --a[n() - 1]; p(q); p(a[0] + "," + a[1] + "," + a[2] + a[3]); p(cnt);
        long[] la = {1, 2, 3}; la[1] <<= 5; p(la[1]++ + ++la[1]); double[] da = new double[2]; da[1] = da[0] = 4; p(da[1]--); p(da[1]); String[] sa = {"a", null}; sa[1] += sa[0] += "z"; p(sa[1]); char[] ca = {'a', 98}; ca[0] += 1; ca[1]++; p(ca[0]); p(ca[1]); byte[] ba = new byte[2]; ba[0]--; ba[1] = ba[0]; p(ba[1]); p(ba[0] >>> 28); p((byte) 200); p((short) 70000); p((char) 97); p((int) 1e20); p((long) Double.NaN); p((int) -1.9f); p((byte) 300.7);
        boolean[] za = {true, false}; za[1] = za[0] && !za[1]; p(za[1]); za[0] &= false; p(za[0]); self(this).l = 4; self(this).l += 3; p(self(this).l--); p(l); self(this).sf = 9; p(sf); p(cnt);
    }
    static void final_(int a, long b, double c, String d, float e) { b++; c -= 1; e *= 2; a <<= b; p(a + b + c + d + e); }
    static int big(int n) { return n <= 1 ? 1 : n * big(n - 1); }
    public static void main(String argv[]) throws Exception {
        p(S); p(C1); p(CH); p(DD); p(FF); p(BIG); p(tab[2]); p(tt[1][1] + tt.length + tt[2].length); p(bs[2]); p(Form0.NAME); p(Quad.SIDES);
        Quad s = new Quad(); p(s); p(s.area()); p(s.peek(new Quad(2))); Form0 sh = s; p(sh.area()); p(sh.toString()); p(sh.equals(s)); p(((Base) sh).id);
        try { new Quad(-3).area(); } catch (Oops e) { p(e.code + e.getMessage()); }
        for (int i = 0; i < 10; i++) p(fin(i)); p(fin2()); p(fin3()); p(fin4()); p(fin5(s)); fin6(); p(fin7());
        for (int i = -1; i < 6; i++) p(sw(i)); p(sw(-100000)); p(sw(100)); for (char c = 'a'; c <= 'f'; c++) p(sw2(c));
        double nan = 0.0 / 0; p(cmp(1, 2)); p(cmp(2, 1)); p(cmp(1, 1)); p(cmp(nan, 1)); p(cmp(1, nan)); p(cmpf(1, 2)); p(cmpf(2, 2)); p(cmpf((float) nan, 2)); p(cmpl(1, 2)); p(cmpl(1L << 40, 2));
        new Cases().ops();
        outer: for (int i = 0; i < 5; i++) { for (int j = 0; j < 5; j++) { if (j == 3) continue outer; if (i == 2) break outer; if ((i + j) % 2 == 0) continue; p(i * 10 + j); } }
        x: { if (tab.length == 3) break x; p("never"); }
        cnt = 0; if (t(1) && ff(2) || t(4) && !ff(8)) p("yes"); p(cnt); boolean bb = ff(1) || t(2) ? t(3) : ff(4); p(bb); p(cnt); p(bb ? 1 : 2.5); p(true ? 'a' : 0); p(bb ? s : (Object) "o"); p(bb ? null : "q");
        int[][][] m = new int[2][3][]; p(m[1].length); p(m[1][2] == null); long[][] mm = new long[2][2]; mm[1][1] = 5; p(mm[1][1]); Object o = m; p(o instanceof int[][][]); p(o instanceof Object[]); p(o instanceof String); int[] cl = (int[]) tab.clone(); cl[0] = 99; p(tab[0]); p(((Object[]) o).length);
        int w = 0; do { w += 2; if (w == 4) continue; if (w > 8) break; } while (w < 100); p(w); while (w-- > 0) if (w % 5 == 0) p(w); for (;;) { if (++w > 3) break; }
        Vector v = new Vector(); v.addElement("one"); v.addElement(new Integer(2)); for (Enumeration e = v.elements(); e.hasMoreElements(); ) p(e.nextElement()); Hashtable h = new Hashtable(); h.put("k", v); p((String) ((Vector) h.get("k")).elementAt(0));
        StringBuffer sb = new StringBuffer(); sb.append('a').append(1).append("z").append(2.0); p(sb.toString()); p("" + sb + null + new char[0].length); char nul = 0; p(("" + nul + '\u1234' + "\0\377\\\"").length());
        p(5 / 2 + 5 % -3 + -5 / 2 * 100); p(-5 >> 1); p(-5 >>> 28); p(1 << 33); p(1L << 33); p(5.5 % 2); p(0x7fffffff + 1); p('a' + 'b'); p((char) ('a' + 1)); p(-0.0); p(0.0 == -0.0); p(1e300 * 1e10); p(100000L * 100000); p(010 + 0xff); p(1.0f); p(.5e-3);
        try { Object ob = "s"; Integer in = (Integer) ob; } catch (ClassCastException e) { p("cce"); } try { int zz = 0; p(1 / zz); } catch (ArithmeticException e) { p(e.getMessage()); } finally { p("done"); }
        try { o = null; o.hashCode(); } catch (NullPointerException e) { p("npe"); } try { tab[3] = 1; } catch (ArrayIndexOutOfBoundsException e) { p("aioobe"); }
        p(big(5)); int h1 = 0, h2, h3 = 1; if (h1 == 0 && (h2 = 5) > 3) p(h2); final_(1, 2L, 3.0, "4", 5f);
    }
}
public class Compiled extends java.applet.Applet { public void init() { try { Cases.main(null); } catch (Exception e) { System.out.println("failed: " + e); } System.out.println("the end"); } }
