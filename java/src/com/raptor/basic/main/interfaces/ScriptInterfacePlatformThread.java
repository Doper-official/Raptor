package com.raptor.basic.main.interfaces;

import com.raptor.basic.main.enums.ScriptState;

public interface ScriptInterfacePlatformThread {

    default Thread pStart() {
        Thread thread = new Thread(() -> {
            try {
                setup();
                run();

                ScriptState stop = ScriptState.RP_LOOP_CONTINUE;

                while (stop == ScriptState.RP_LOOP_CONTINUE
                        && !Thread.currentThread().isInterrupted()) {
                    stop = loop();
                }
            } finally {
                end();
            }
        });

        thread.start();
        return thread;
    }

    void setup();

    default void run() {}

    default ScriptState loop() {
        return ScriptState.RP_LOOP_END;
    }

    default void end() {}
}