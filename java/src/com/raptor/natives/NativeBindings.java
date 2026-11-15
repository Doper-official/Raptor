package com.raptor.natives;

import java.lang.foreign.*;
import java.lang.invoke.MethodHandle;
import java.nio.file.Path;

final class NativeBindings implements AutoCloseable {

    private final Arena arena;
    private final SymbolLookup library;
    private final Linker linker;

    private final MethodHandle create;
    private final MethodHandle run;
    private final MethodHandle destroy;
    private final MethodHandle lastError;

    NativeBindings(Path dllPath) {
        arena = Arena.ofShared();
        linker = Linker.nativeLinker();

        library = SymbolLookup.libraryLookup(
                dllPath.toAbsolutePath(),
                arena
        );

        create = bind(
                "raptor_first_app_create",
                FunctionDescriptor.of(ValueLayout.ADDRESS)
        );

        run = bind(
                "raptor_first_app_run",
                FunctionDescriptor.of(
                        ValueLayout.JAVA_INT,
                        ValueLayout.ADDRESS
                )
        );

        destroy = bind(
                "raptor_first_app_destroy",
                FunctionDescriptor.ofVoid(ValueLayout.ADDRESS)
        );

        lastError = bind(
                "raptor_last_error",
                FunctionDescriptor.of(ValueLayout.ADDRESS)
        );
    }

    private MethodHandle bind(
            String name,
            FunctionDescriptor descriptor
    ) {
        MemorySegment address = library.find(name)
                .orElseThrow(() ->
                        new UnsatisfiedLinkError(
                                "Missing native function: " + name
                        )
                );

        return linker.downcallHandle(address, descriptor);
    }

    MemorySegment create() {
        try {
            return (MemorySegment) create.invokeExact();
        } catch (Throwable e) {
            throw new RuntimeException(
                    "Failed to create Raptor application", e
            );
        }
    }

    int run(MemorySegment handle) {
        try {
            return (int) run.invokeExact(handle);
        } catch (Throwable e) {
            throw new RuntimeException(
                    "Failed to run Raptor application", e
            );
        }
    }

    void destroy(MemorySegment handle) {
        try {
            destroy.invokeExact(handle);
        } catch (Throwable e) {
            throw new RuntimeException(
                    "Failed to destroy Raptor application", e
            );
        }
    }

    String lastError() {
        try {
            MemorySegment error =
                    (MemorySegment) lastError.invokeExact();

            if(error == null || error.address() == 0){
                return "No Native error message Availabe";
            }

            //give the returned native ptr a readable region
            return error.reinterpret(4096).getString(0);

        } catch (Throwable e) {
            throw new RuntimeException(
                    "Couldn't retrieve native error", e
            );
        }
    }

    @Override
    public void close() {
        arena.close();
    }
}