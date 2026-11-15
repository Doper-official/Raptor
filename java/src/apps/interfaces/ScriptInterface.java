package apps.interfaces;

public interface ScriptInterface {
    void run();
    default void end() {}
}
