package com.raptor.natives;

import java.lang.foreign.MemorySegment;
import java.nio.file.Path;

public final class RaptorNative implements AutoCloseable {

    private final NativeBindings bindings;
    private final MemorySegment handle;

    private static final String expectedVersion = "0.0.6";
    private boolean closed = false;

    private RaptorNative(Path dllPath) {
        NativeBindings nativeBindings = new NativeBindings(dllPath, expectedVersion);

        MemorySegment nativeHandle;

        try {
            nativeHandle = nativeBindings.create();

            if (nativeHandle.equals(MemorySegment.NULL)) {
                throw new IllegalStateException(
                        "Failed to create native handle: "
                                + nativeBindings.lastError()
                );
            }

        } catch (RuntimeException | Error e) {
            nativeBindings.close();
            throw e;
        }

        bindings = nativeBindings;
        handle = nativeHandle;
    }

    public static String getVersion() { return expectedVersion;}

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
