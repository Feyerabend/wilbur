package java.applet;
import java.awt.*; import java.net.URL;

public class Applet extends Panel implements AppletContext {
    public Applet() {}
    private static native String ask(String what);
    private static native void status(String s);
    private static native void open(String url);
    private static URL url(String s) { try { return new URL(s); } catch (java.net.MalformedURLException e) { return null; } }
    public void init() {}
    public void start() {}
    public void stop() {}
    public void destroy() {}
    public boolean isActive() { return true; }
    public String getParameter(String name) { return ask("P" + name); }
    public URL getDocumentBase() { return url(ask("D")); }
    public URL getCodeBase() { return url(ask("C")); }
    public AppletContext getAppletContext() { return this; }
    public void showStatus(String s) { status(s); }
    public void showDocument(URL u) { if (u != null) open(u.toString()); }
    public void showDocument(URL u, String target) { showDocument(u); }
    public Image getImage(URL u) { return Image.fetch(u == null ? "" : u.toString()); }
    public Image getImage(URL u, String name) {
        try { return getImage(new URL(u, name)); } catch (java.net.MalformedURLException e) { return getImage((URL) null); }
    }
    public AudioClip getAudioClip(URL u) { return new Silence(); }
    public AudioClip getAudioClip(URL u, String name) { return new Silence(); }
    public void play(URL u) {}
    public void play(URL u, String name) {}
    public String getAppletInfo() { return null; }
    public String[][] getParameterInfo() { return null; }
    /* an applet cannot change the room the page gives it */
    public void resize(int w, int h) { if (width() == 0) super.resize(w, h); }
    private int width() { return size().width; }
}
