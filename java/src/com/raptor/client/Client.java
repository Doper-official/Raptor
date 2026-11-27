package com.raptor.client;

import com.raptor.basic.main.interfaces.ScriptInterfacePlatformThread;
import com.raptor.natives.RaptorNative;

public class Client implements ScriptInterfacePlatformThread {

    private RaptorNative raptor;

    @Override
    public void setup(){
        raptor = RaptorNative.load();
    }

    @Override
    public void run(){
        raptor.run();
    }

    @Override
    public void end(){
        if(raptor != null){
            raptor.close();
            raptor = null;
        }
    }
}
