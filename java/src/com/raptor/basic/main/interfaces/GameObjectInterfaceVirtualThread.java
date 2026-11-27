package com.raptor.basic.main.interfaces;

import com.raptor.basic.main.enums.ScriptState;

public interface GameObjectInterfaceVirtualThread {
    default Thread start() {
        return Thread.startVirtualThread(()-> {
            try{
                setup();

                ScriptState stop = ScriptState.RP_LOOP_CONTINUE;
                while(stop == ScriptState.RP_LOOP_CONTINUE) {
                    stop = loop();
                }
            } finally {
                end();
            }
        });
    }
    void setup();
    default ScriptState loop() { return ScriptState.RP_LOOP_END; }
    default void end() {}
}
