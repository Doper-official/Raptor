cmake_minimum_required(VERSION 3.20)

project(Raptor LANGUAGES C CXX)

# ============================================================
# Language standards
# ============================================================

set(CMAKE_C_STANDARD 23)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# ============================================================
# Platform
# ============================================================

if(NOT WIN32)
    message(FATAL_ERROR
        "Raptor currently supports Windows only."
    )
endif()

# ============================================================
# Directories
# ============================================================

set(RAPTOR_ROOT "${CMAKE_CURRENT_SOURCE_DIR}")

set(RAPTOR_TEST_DIR
    "${RAPTOR_ROOT}/Test builds"
)

set(RAPTOR_RELEASE_DIR
    "${RAPTOR_ROOT}/Release builds"
)

file(MAKE_DIRECTORY
    "${RAPTOR_TEST_DIR}"
    "${RAPTOR_RELEASE_DIR}"
)

# ============================================================
# Vulkan SDK
# ============================================================

set(
    RAPTOR_VULKAN_SDK_ROOT
    "$ENV{VULKAN_SDK}"
    CACHE PATH
    "Path to the Vulkan SDK"
)

if(RAPTOR_VULKAN_SDK_ROOT STREQUAL "")
    message(FATAL_ERROR
        "VULKAN_SDK is not configured.\n"
        "Install the Vulkan SDK and set the VULKAN_SDK "
        "environment variable, or configure using:\n"
        "-DRAPTOR_VULKAN_SDK_ROOT=\"path/to/VulkanSDK\""
    )
endif()

set(
    ENV{VULKAN_SDK}
    "${RAPTOR_VULKAN_SDK_ROOT}"
)

find_package(Vulkan REQUIRED)

# ============================================================
# Java
# ============================================================

find_package(
    Java 22
    COMPONENTS Development
    QUIET
)

if(Java_FOUND)
    message(STATUS
        "Java compiler: ${Java_JAVAC_EXECUTABLE}"
    )
    message(STATUS
        "Java version: ${Java_VERSION}"
    )
else()
    message(WARNING
        "Java Development Kit 22+ not found. "
        "Java compilation is disabled."
    )
endif()

# Java source directory

set(
    RAPTOR_JAVA_SOURCE_DIR
    "${RAPTOR_ROOT}/java/src"
)

# Automatically discover Java files.

file(
    GLOB_RECURSE RAPTOR_JAVA_SOURCES
    CONFIGURE_DEPENDS
    LIST_DIRECTORIES FALSE
    "${RAPTOR_JAVA_SOURCE_DIR}/*.java"
)

# Java output directories

set(
    RAPTOR_JAVA_DEBUG_DIR
    "${RAPTOR_TEST_DIR}/java"
)

set(
    RAPTOR_JAVA_RELEASE_DIR
    "${RAPTOR_RELEASE_DIR}/java"
)

if(Java_FOUND AND RAPTOR_JAVA_SOURCES)

    add_custom_target(JavaApp

        COMMAND
            "${CMAKE_COMMAND}" -E make_directory
            "$<IF:$<CONFIG:Debug>,${RAPTOR_JAVA_DEBUG_DIR},${RAPTOR_JAVA_RELEASE_DIR}>"

        COMMAND
            "${Java_JAVAC_EXECUTABLE}"
            -d "$<IF:$<CONFIG:Debug>,${RAPTOR_JAVA_DEBUG_DIR},${RAPTOR_JAVA_RELEASE_DIR}>"
            ${RAPTOR_JAVA_SOURCES}

        DEPENDS
            ${RAPTOR_JAVA_SOURCES}

        WORKING_DIRECTORY
            "${RAPTOR_ROOT}"

        COMMENT
            "Compiling Raptor Java sources for $<CONFIG>"

        VERBATIM
    )

    message(STATUS
        "Java source directory: ${RAPTOR_JAVA_SOURCE_DIR}"
    )

    message(STATUS
        "Java source count: ${RAPTOR_JAVA_SOURCES}"
    )

elseif(Java_FOUND)

    message(WARNING
        "No Java source files found in ${RAPTOR_JAVA_SOURCE_DIR}"
    )

endif()

# ============================================================
# Dependencies
# ============================================================

include(FetchContent)

# GLFW

set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(GLFW_INSTALL OFF CACHE BOOL "" FORCE)

FetchContent_Declare(
    glfw
    GIT_REPOSITORY https://github.com/glfw/glfw.git
    GIT_TAG 3.4
    GIT_SHALLOW TRUE
)

# GLM

FetchContent_Declare(
    glm
    GIT_REPOSITORY https://github.com/g-truc/glm.git
    GIT_TAG 1.0.1
    GIT_SHALLOW TRUE
)

# TinyOBJLoader

FetchContent_Declare(
    tinyobjloader
    GIT_REPOSITORY https://github.com/tinyobjloader/tinyobjloader.git
    GIT_TAG release
    GIT_SHALLOW TRUE
)

# TinyGLTF

set(TINYGLTF_HEADER_ONLY ON CACHE BOOL "" FORCE)
set(TINYGLTF_INSTALL OFF CACHE BOOL "" FORCE)
set(TINYGLTF_BUILD_LOADER_EXAMPLE OFF CACHE BOOL "" FORCE)
set(TINYGLTF_BUILD_GL_EXAMPLES OFF CACHE BOOL "" FORCE)
set(TINYGLTF_BUILD_TESTS OFF CACHE BOOL "" FORCE)

FetchContent_Declare(
    tinygltf
    GIT_REPOSITORY https://github.com/syoyo/tinygltf.git
    GIT_TAG v2.9.5
    GIT_SHALLOW TRUE
)

FetchContent_MakeAvailable(
    glfw
    glm
    tinyobjloader
    tinygltf
)

# ============================================================
# Shader compilation
# ============================================================

set(
    RAPTOR_SHADER_SOURCE_DIR
    "${RAPTOR_ROOT}/shaders"
)

set(
    SHADER_SCRIPT
    "${RAPTOR_SHADER_SOURCE_DIR}/compileShaders.bat"
)

if(NOT EXISTS "${SHADER_SCRIPT}")
    message(FATAL_ERROR
        "Shader compilation script not found:\n${SHADER_SCRIPT}"
    )
endif()

add_custom_target(CompileShaders ALL

    COMMAND
        "${CMAKE_COMMAND}" -E env
        "VULKAN_SDK=${RAPTOR_VULKAN_SDK_ROOT}"
        cmd /c call "${SHADER_SCRIPT}"

    WORKING_DIRECTORY
        "${RAPTOR_SHADER_SOURCE_DIR}"

    COMMENT
        "Compiling Vulkan shaders"

    VERBATIM
)

# ============================================================
# Model copying
# ============================================================

set(
    RAPTOR_MODELS_DIR
    "${RAPTOR_ROOT}/models"
)

set(
    MODEL_COPY_SCRIPT
    "${RAPTOR_ROOT}/copyModels.bat"
)

if(NOT IS_DIRECTORY "${RAPTOR_MODELS_DIR}")
    message(FATAL_ERROR
        "Models directory not found:\n${RAPTOR_MODELS_DIR}"
    )
endif()

if(NOT EXISTS "${MODEL_COPY_SCRIPT}")
    message(FATAL_ERROR
        "Model copy script not found:\n${MODEL_COPY_SCRIPT}"
    )
endif()

add_custom_target(CopyModels ALL

    COMMAND
        cmd /c call "${MODEL_COPY_SCRIPT}"

    WORKING_DIRECTORY
        "${RAPTOR_ROOT}"

    COMMENT
        "Copying Raptor models"

    VERBATIM
)

# ============================================================
# Texture copying
# ============================================================

set(
    TEXTURE_COPY_SCRIPT
    "${RAPTOR_ROOT}/copyTextures.bat"
)

if(NOT EXISTS "${TEXTURE_COPY_SCRIPT}")
    message(FATAL_ERROR
        "Texture copy script not found:\n${TEXTURE_COPY_SCRIPT}"
    )
endif()

add_custom_target(CopyTextures ALL

    COMMAND
        cmd /c call "${TEXTURE_COPY_SCRIPT}"

    WORKING_DIRECTORY
        "${RAPTOR_ROOT}"

    COMMENT
        "Copying Raptor textures"

    VERBATIM
)

# ============================================================
# Raptor native engine DLL
# ============================================================

add_library(raptor SHARED

    # Core

    src/raptor_api.cpp
    src/first_app.cpp
    src/rap_window.cpp
    src/rap_device.cpp
    src/rap_renderer.cpp
    src/rap_swap_chain.cpp
    src/rap_pipeline.cpp

    src/buffers/rap_buffer.cpp

    src/rap_game_object.cpp
    src/rap_camera.cpp
    src/rap_model.cpp
    src/rap_descriptors.cpp
    src/rap_image.cpp

    src/keyboard_movement_controller.cpp

    src/rap_cubemap.cpp
    src/rap_cubemap_loader.cpp

    # TinyGLTF implementation

    src/tinygltf_impl.cpp

    # Rendering systems

    src/systems/point_light_system.cpp
    src/systems/simple_render_system.cpp
    src/systems/deferred_lighting_system.cpp
    src/systems/directional_shadow_system.cpp
    src/systems/skybox_system.cpp
    src/systems/panorama_to_cubemap_system.cpp
    src/systems/virtual_shadow_map_system.cpp
    src/systems/vsm_page_marking_system.cpp

    # Geometry buffers

    src/buffers/rap_geometry_buffer.cpp
)

# ============================================================
# Include directories
# ============================================================

target_include_directories(raptor

    PUBLIC
        "${RAPTOR_ROOT}/include"
)

# ============================================================
# Linking
# ============================================================

target_link_libraries(raptor

    PRIVATE
        glfw
        glm::glm
        Vulkan::Vulkan
        tinyobjloader
        tinygltf
)

# ============================================================
# Windows DLL configuration
# ============================================================

target_compile_definitions(raptor

    PRIVATE
        RAPTOR_BUILD_DLL
        WIN32_LEAN_AND_MEAN
        NOMINMAX
)

target_link_libraries(raptor

    PRIVATE
        shell32
        ole32
        propsys
)

# ============================================================
# Build dependencies
# ============================================================

add_dependencies(raptor
    CompileShaders
    CopyModels
    CopyTextures
)

if(TARGET JavaApp)
    add_dependencies(raptor JavaApp)
endif()

# ============================================================
# Output directories
# ============================================================

set_target_properties(raptor PROPERTIES

    OUTPUT_NAME "raptor"

    RUNTIME_OUTPUT_DIRECTORY_DEBUG
        "${RAPTOR_TEST_DIR}"

    LIBRARY_OUTPUT_DIRECTORY_DEBUG
        "${RAPTOR_TEST_DIR}"

    ARCHIVE_OUTPUT_DIRECTORY_DEBUG
        "${RAPTOR_TEST_DIR}/lib"

    RUNTIME_OUTPUT_DIRECTORY_RELEASE
        "${RAPTOR_RELEASE_DIR}"

    LIBRARY_OUTPUT_DIRECTORY_RELEASE
        "${RAPTOR_RELEASE_DIR}"

    ARCHIVE_OUTPUT_DIRECTORY_RELEASE
        "${RAPTOR_RELEASE_DIR}/lib"

    RUNTIME_OUTPUT_DIRECTORY_RELWITHDEBINFO
        "${RAPTOR_RELEASE_DIR}"

    LIBRARY_OUTPUT_DIRECTORY_RELWITHDEBINFO
        "${RAPTOR_RELEASE_DIR}"

    ARCHIVE_OUTPUT_DIRECTORY_RELWITHDEBINFO
        "${RAPTOR_RELEASE_DIR}/lib"

    RUNTIME_OUTPUT_DIRECTORY_MINSIZEREL
        "${RAPTOR_RELEASE_DIR}"

    LIBRARY_OUTPUT_DIRECTORY_MINSIZEREL
        "${RAPTOR_RELEASE_DIR}"

    ARCHIVE_OUTPUT_DIRECTORY_MINSIZEREL
        "${RAPTOR_RELEASE_DIR}/lib"
)

# ============================================================
# C launcher
# ============================================================

if(EXISTS "${RAPTOR_ROOT}/C/launcher.c")

    add_executable(RaptorJarLauncher
        C/launcher.c
    )

    set_target_properties(RaptorJarLauncher PROPERTIES

        WIN32_EXECUTABLE FALSE

        RUNTIME_OUTPUT_DIRECTORY_DEBUG
            "${RAPTOR_TEST_DIR}"

        RUNTIME_OUTPUT_DIRECTORY_RELEASE
            "${RAPTOR_RELEASE_DIR}"

        RUNTIME_OUTPUT_DIRECTORY_RELWITHDEBINFO
            "${RAPTOR_RELEASE_DIR}"

        RUNTIME_OUTPUT_DIRECTORY_MINSIZEREL
            "${RAPTOR_RELEASE_DIR}"
    )

    target_link_libraries(RaptorJarLauncher

        PRIVATE
            user32
            shell32
    )

    if(MSVC)

        target_compile_options(RaptorJarLauncher

            PRIVATE
                /W4
                $<$<CONFIG:Release>:/O2>
        )

    endif()

    add_dependencies(RaptorJarLauncher
        CompileShaders
        CopyModels
        CopyTextures
    )

    add_dependencies(raptor RaptorJarLauncher)

else()

    message(WARNING
        "C/launcher.c not found. "
        "RaptorJarLauncher target disabled."
    )

endif()

# ============================================================
# Build information
# ============================================================

message(STATUS "========================================")
message(STATUS "       RAPTOR ENGINE CONFIGURATION")
message(STATUS "========================================")

message(STATUS "Root: ${RAPTOR_ROOT}")

message(STATUS "Vulkan SDK: ${RAPTOR_VULKAN_SDK_ROOT}")

message(STATUS "C standard: C23")
message(STATUS "C++ standard: C++23")

message(STATUS "Debug output: ${RAPTOR_TEST_DIR}")
message(STATUS "Release output: ${RAPTOR_RELEASE_DIR}")

message(STATUS "Models: ${RAPTOR_MODELS_DIR}")

message(STATUS "Shader directory: ${RAPTOR_SHADER_SOURCE_DIR}")

message(STATUS "Java enabled: ${Java_FOUND}")

if(Java_FOUND)
    message(STATUS "Java compiler: ${Java_JAVAC_EXECUTABLE}")
endif()

message(STATUS "========================================")