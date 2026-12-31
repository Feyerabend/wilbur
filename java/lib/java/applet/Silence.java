package java.applet;
import java.awt.*; import java.net.URL;

/* Wilbur has no sound. */
class Silence implements AudioClip {
    public void play() {}
    public void loop() {}
    public void stop() {}
}
