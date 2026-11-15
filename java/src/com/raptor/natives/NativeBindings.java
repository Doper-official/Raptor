
package com.raptor.natives;

import java.lang.foreign.*;
import java.lang.invoke.MethodHandle;
import java.nio.file.Path;
import java.util.Objects;

final class NativeBindings implements AutoCloseable {

    private final Arena arena;
    private final SymbolLookup library;
    private final Linker linker;

    private final MethodHandle create;
    private final MethodHandle run;
    private final MethodHandle getVersion;
    private final MethodHandle destroy;
    private final MethodHandle lastError;

    private final String expectedVersion;
    private final String actualVersion;

    NativeBindings(Path dllPath, String expectedVersion) {

        arena = Arena.ofShared();
        this.expectedVersion = Objects.requireNonNull(expectedVersion);

        try {
            linker = Linker.nativeLinker();

            library = SymbolLookup.libraryLookup(
                    dllPath.toAbsolutePath(),
                    arena
            );

            // Bind native functions first.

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

            getVersion = bind(
                    "raptor_get_version",
                    FunctionDescriptor.of(ValueLayout.ADDRESS)
            );

            destroy = bind(
                    "raptor_first_app_destroy",
                    FunctionDescriptor.ofVoid(ValueLayout.ADDRESS)
            );

            lastError = bind(
                    "raptor_last_error",
                    FunctionDescriptor.of(ValueLayout.ADDRESS)
            );

            // Only retrieve the version AFTER binding the function.

            actualVersion = getVersion();

        } catch (RuntimeException | Error e) {
            arena.close();
            throw e;
        }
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

        // Check compatibility BEFORE creating the application.

        if (!expectedVersion.equals(actualVersion)) {
            throw new IllegalStateException(
                    "Raptor DLL version mismatch! Expected: "
                            + expectedVersion
                            + ", Found: "
                            + actualVersion
            );
        }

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

    String getVersion() {
        try {
            MemorySegment version =
                    (MemorySegment) getVersion.invokeExact();

            if (version == null || version.address() == 0) {
                throw new IllegalStateException(
                        "Native DLL returned a null version"
                );
            }

            return version.reinterpret(64).getString(0);

        } catch (Throwable e) {
            throw new RuntimeException(
                    "Failed to get Raptor application version", e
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

            if (error == null || error.address() == 0) {
                return "No native error message available";
            }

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