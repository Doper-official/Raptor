package com.raptor.basic.main.interfaces;

import com.raptor.basic.main.enums.ScriptState;

public interface ScriptInterface {
    default void start() {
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
    }

    void setup();

    default void run() {}

    default ScriptState loop() {
        return ScriptState.RP_LOOP_END;
    }

    default void end() {}
}
