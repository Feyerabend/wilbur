package java.util;

public class Random {
    private long seed;
    public Random() { this(System.currentTimeMillis()); }
    public Random(long s) { setSeed(s); }
    public synchronized void setSeed(long s) { seed = (s ^ 0x5DEECE66DL) & ((1L << 48) - 1); }
    private synchronized int next(int bits) { seed = seed * 0x5DEECE66DL + 0xBL & (1L << 48) - 1; return (int) (seed >>> 48 - bits); }
    public int nextInt() { return next(32); }
    public long nextLong() { return ((long) next(32) << 32) + next(32); }
    public float nextFloat() { return next(24) / (float) (1 << 24); }
    public double nextDouble() { return (((long) next(26) << 27) + next(27)) / (double) (1L << 53); }
    public synchronized double nextGaussian() {
        double a, b, s;
        do { a = 2 * nextDouble() - 1; b = 2 * nextDouble() - 1; s = a * a + b * b; } while (s >= 1 || s == 0);
        return a * Math.sqrt(-2 * Math.log(s) / s);
    }
}
