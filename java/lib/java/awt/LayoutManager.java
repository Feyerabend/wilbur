package java.awt;

public interface LayoutManager {
    void addLayoutComponent(String name, Component c);
    void removeLayoutComponent(Component c);
    Dimension preferredLayoutSize(Container p);
    Dimension minimumLayoutSize(Container p);
    void layoutContainer(Container p);
}
