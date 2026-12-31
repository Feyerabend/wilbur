package java.applet;
import java.awt.*; import java.net.URL;

public interface AppletContext {
    Image getImage(URL u);
    AudioClip getAudioClip(URL u);
    void showDocument(URL u);
    void showDocument(URL u, String target);
    void showStatus(String s);
}
