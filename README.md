# Raptor 😛😎

### "It was supposed to be a small school project (oopsies)."

A custom, modular game engine built with **C++23 and Vulkan**.

Raptor is focused on real-time rendering, native performance, modular architecture, and Java-to-C++ interoperability through the Java Foreign Function and Memory API.

Project Start Date: August 18th 2026
Project GIT Upload Date: October 17th 2026
Project Latest Update Date: November 30th 2026

---

## Features

### Rendering

- Custom Vulkan rendering engine.
- Deferred rendering architecture.
- G-buffer-based rendering.
- Directional lighting.
- Directional shadow mapping.
- Skybox rendering.
- Cubemap support.
- Panorama-to-cubemap conversion.
- Custom shader pipeline.

### Models and Assets

- glTF and GLB model loading using TinyGLTF.
- Wavefront OBJ model loading using TinyOBJLoader.
- Texture loading.
- Cubemap and panorama textures.

### Native Engine

- C++23 engine implementation.
- C-compatible native API.
- Shared native library (`raptor.dll`).
- Native application creation, execution, and destruction.
- Native error reporting.

### Java Integration

- Java-based engine control.
- Java Foreign Function and Memory API (FFM).
- C++ DLL interoperability.
- Java wrapper API.
- Native resource management through `AutoCloseable`.
- No JNI dependency.

### Build System

- CMake.
- MSVC support.
- Vulkan SDK shader compilation through `glslc`.
- Automatic dependency fetching through CMake FetchContent.
- Separate Test and Release build directories.
- Native console launcher.

### Line Count (excluding build systems)
- ~12691

---

## Tech Stack

| Component | Technology |
|---|---|
| Main language | C++23 |
| Native API | C |
| Java API | Java 22+ |
| Graphics API | Vulkan |
| Windowing | GLFW |
| Mathematics | GLM |
| OBJ loading | TinyOBJLoader |
| glTF/GLB loading | TinyGLTF |
| Shader compiler | glslc |
| Build system | CMake |
| Java interoperability | Foreign Function and Memory API |

---

## Project Structure

```text
Raptor/
│
├── C/
│   └── launcher.c
│
├── include/
│
├── java/
│   └── src/
│       ├── apps/
│       └── com/
│           └── raptor/
│               └── natives/
│
├── models/
│
├── shaders/
│   └── compileShaders.bat
│
├── src/
│   ├── buffers/
│   └── systems/
│
├── Test builds/
│
├── Release builds/
│
├── CMakeLists.txt
├── copyModels.bat
└── copyTextures.bat
```

The project structure may change as development continues.

---

## Requirements

Raptor currently targets Windows.

Required software:

- Windows 10 or newer.
- CMake 3.20 or newer.
- Visual Studio 2022 or newer with C/C++ development tools.
- Vulkan SDK.
- Java Development Kit 27 recomended.
- Git.
- Ninja (if using the Ninja generator).

The Vulkan SDK must be installed and the `VULKAN_SDK` environment variable must point to its installation directory.

---

## Building

### 1. Clone the repository

```bash
git clone https://github.com/Doper-official/Raptor.git
cd Raptor
```

### 2. Configure CMake

Using Ninja:

```bash
cmake -S . -B "out/build/x64-Release" -G Ninja -DCMAKE_BUILD_TYPE=Release
```

If the Vulkan SDK environment variable is not configured:

```bash
cmake -S . -B "out/build/x64-Release" -G Ninja -DCMAKE_BUILD_TYPE=Release -DRAPTOR_VULKAN_SDK_ROOT="path/to/VulkanSDK"
```

### 3. Build

```bash
cmake --build "out/build/x64-Release"
```

CMake handles:

- Dependency configuration.
- Vulkan shader compilation.
- Model copying.
- Texture copying.
- Java source compilation when a compatible JDK is found.
- Native DLL compilation.
- Native launcher compilation.

### Build outputs

Debug builds are placed in:

```text
Test builds/
```

Release builds are placed in:

```text
Release builds/
```

Java class files are placed in the corresponding `java/` directory.

---

## Java Native API

Raptor provides a Java wrapper around its native C++ engine.

The native engine is exposed through a C-compatible API and accessed from Java using the Foreign Function and Memory API.

Example:

```java
package apps;

import com.raptor.natives.RaptorNative;

public class Main {

    public static void main(String[] args) {

        try (RaptorNative raptor = RaptorNative.load()) {

            raptor.run();

        }

    }
}
```

The Java wrapper manages the native application handle and releases native resources when closed.

The native DLL must be available at the path supplied to `RaptorNative.load()` or in the working directory when using the default `load()` method.

Java applications using the native API must enable native access at runtime:

```bash
java --enable-native-access=ALL-UNNAMED -jar Raptor-Release.jar
```

---

## Development Status

**Raptor is a work in progress.**

Implemented components include:

- Vulkan rendering infrastructure.
- Deferred rendering.
- Directional shadow mapping.
- Model loading.
- Texture loading.
- Skybox and cubemap systems.
- Java FFM native integration.
- Native application lifecycle API.
- Windows launcher and build infrastructure.

Some systems and APIs are still evolving. Features, architecture, and interfaces may change without notice.

---

## Goals

- Develop a modular, high-performance Vulkan engine.
- Expand the deferred rendering pipeline.
- Improve lighting and shadow systems.
- Develop reusable native engine components.
- Expand Java-to-C++ interoperability.
- Explore efficient memory management.
- Improve asset loading and rendering performance.
- Build a flexible foundation for future game development.

---

## Dependencies and Credits

Raptor uses the following open-source projects:

- [Vulkan](https://www.vulkan.org/)
- [GLFW](https://www.glfw.org/)
- [GLM](https://github.com/g-truc/glm)
- [TinyOBJLoader](https://github.com/tinyobjloader/tinyobjloader)
- [TinyGLTF](https://github.com/syoyo/tinygltf)

Their respective licenses and notices apply.

---

## License

Raptor is distributed under the license specified in the repository's `LICENSE` file.

See that file for the applicable permissions, conditions, and limitations.