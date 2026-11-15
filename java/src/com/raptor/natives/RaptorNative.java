package com.raptor.natives;

import java.lang.foreign.MemorySegment;
import java.nio.file.Path;

public final class RaptorNative implements AutoCloseable {

    private final NativeBindings bindings;
    private final MemorySegment handle;

    private boolean closed = false;

    private RaptorNative(Path dllPath) {
        bindings = new NativeBindings(dllPath);

        MemorySegment nativeHandle;

        try{
            nativeHandle = bindings.create();

            if(nativeHandle.equals(MemorySegment.NULL)) {
                throw new RuntimeException("Failed to create native handle"
                + bindings.lastError());
            }
        }
        catch (RuntimeException e){
            throw new RuntimeException(
                    "Raptor creation failed", e
            );
        }
        handle = nativeHandle;
    }

    public static RaptorNative load() {
        return load(Path.of("raptor.dll"));
    }

    public static RaptorNative load(Path dllPath) {
        return new  RaptorNative(dllPath);
    }

    public void run() {
        if (closed) {
            throw new IllegalStateException("Raptor has been closed");
        }

        int result =
                bindings.run(handle);

        if(result != 0){
            throw new RuntimeException(
                    "Raptor runtime Failed" + bindings.lastError()
            );
        }
    }

    @Override
    public void close() {
        if(closed) {
            return;
        }

        closed = true;

        try{
            bindings.destroy(handle);
        } finally{
            bindings.close();
        }
    }
}
