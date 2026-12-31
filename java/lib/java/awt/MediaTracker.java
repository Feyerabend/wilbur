package java.awt;

public class MediaTracker {
    private Image[] im = new Image[8];
    private int[] ids = new int[8];
    private int n;
    public MediaTracker(Component c) {}
    public void addImage(Image i, int id) {
        if (n == ids.length) {
            Image[] a = new Image[n * 2]; int[] b = new int[n * 2];
            System.arraycopy(im, 0, a, 0, n); System.arraycopy(ids, 0, b, 0, n);
            im = a; ids = b;
        }
        im[n] = i; ids[n++] = id;
    }
    private boolean done(boolean all, int id, int from) {
        for (int i = 0; i < n; i++) if ((all || ids[i] == id) && im[i].state() < from) return false;
        return true;
    }
    public boolean checkID(int id) { return done(false, id, 1); }
    public boolean checkID(int id, boolean load) { return checkID(id); }
    public boolean checkAll() { return done(true, 0, 1); }
    public boolean checkAll(boolean load) { return checkAll(); }
    public void waitForID(int id) throws InterruptedException { while (!checkID(id)) Thread.sleep(20L); }
    public void waitForAll() throws InterruptedException { while (!checkAll()) Thread.sleep(20L); }
    public boolean isErrorAny() { for (int i = 0; i < n; i++) if (im[i].state() == 2) return true; return false; }
    public boolean isErrorID(int id) { for (int i = 0; i < n; i++) if (ids[i] == id && im[i].state() == 2) return true; return false; }
}
