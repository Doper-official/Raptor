package com.raptor.basic.main.interfaces;

public interface GameObjectInterface {
    default Thread start() {
        return Thread.startVirtualThread(()-> {
            try{
                setup();

                boolean stop = false;
                while(!stop) {
                    stop = loop();
                }
            } finally {
                end();
            }
        });
    }
    void setup();
    default boolean loop() { return true; }
    default void end() {}
}
