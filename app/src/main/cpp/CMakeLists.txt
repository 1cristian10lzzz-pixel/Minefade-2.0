cmake_minimum_required(VERSION 3.22.1)
project(minefade_native_engine LANGUAGES C CXX)

# Rust owns deterministic gameplay simulation and animation evaluation.
# OpenGL ES and RmlUi stay in this C++ library as the platform rendering adapters.
find_program(CARGO_EXECUTABLE cargo REQUIRED)
get_filename_component(MINEFADE_NATIVE_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../../../" ABSOLUTE)
set(MINEFADE_RUST_MANIFEST "${MINEFADE_NATIVE_ROOT}/rust-core/Cargo.toml")
set(MINEFADE_RUST_TARGET_DIR "${CMAKE_CURRENT_BINARY_DIR}/rust-target")

# Resolve the NDK host prebuilt directory instead of assuming the build host is Linux.
# Android Studio/CI may build from Linux, macOS (Intel/Apple Silicon), or Windows.
if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Linux")
    if(CMAKE_HOST_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64)$")
        set(MINEFADE_NDK_HOST "linux-aarch64")
    else()
        set(MINEFADE_NDK_HOST "linux-x86_64")
    endif()
elseif(CMAKE_HOST_SYSTEM_NAME STREQUAL "Darwin")
    if(CMAKE_HOST_SYSTEM_PROCESSOR MATCHES "^(arm64|aarch64)$")
        set(MINEFADE_NDK_HOST "darwin-arm64")
    else()
        set(MINEFADE_NDK_HOST "darwin-x86_64")
    endif()
elseif(CMAKE_HOST_SYSTEM_NAME STREQUAL "Windows")
    set(MINEFADE_NDK_HOST "windows-x86_64")
else()
    message(FATAL_ERROR "Unsupported host for Minefade Android NDK: ${CMAKE_HOST_SYSTEM_NAME}/${CMAKE_HOST_SYSTEM_PROCESSOR}")
endif()

set(MINEFADE_NDK_BIN "${CMAKE_ANDROID_NDK}/toolchains/llvm/prebuilt/${MINEFADE_NDK_HOST}/bin")
if(ANDROID_ABI STREQUAL "arm64-v8a")
    set(MINEFADE_RUST_TARGET "aarch64-linux-android")
    set(MINEFADE_RUST_TARGET_TOKEN "AARCH64_LINUX_ANDROID")
    set(MINEFADE_RUST_LINKER "${MINEFADE_NDK_BIN}/aarch64-linux-android24-clang")
elseif(ANDROID_ABI STREQUAL "armeabi-v7a")
    set(MINEFADE_RUST_TARGET "armv7-linux-androideabi")
    set(MINEFADE_RUST_TARGET_TOKEN "ARMV7_LINUX_ANDROIDEABI")
    set(MINEFADE_RUST_LINKER "${MINEFADE_NDK_BIN}/armv7a-linux-androideabi24-clang")
else()
    message(FATAL_ERROR "Minefade Rust core has no Android target mapping for ABI: ${ANDROID_ABI}")
endif()
if(WIN32)
    set(MINEFADE_RUST_LINKER "${MINEFADE_RUST_LINKER}.cmd")
endif()
if(NOT EXISTS "${MINEFADE_RUST_LINKER}")
    message(FATAL_ERROR "Rust linker not found: ${MINEFADE_RUST_LINKER}. Check the installed Android NDK host tools.")
endif()

set(MINEFADE_RUST_LIBRARY
    "${MINEFADE_RUST_TARGET_DIR}/${MINEFADE_RUST_TARGET}/release/libminefade_core.a")
add_custom_command(
    OUTPUT "${MINEFADE_RUST_LIBRARY}"
    COMMAND ${CMAKE_COMMAND} -E env
        "CARGO_TARGET_DIR=${MINEFADE_RUST_TARGET_DIR}"
        "CARGO_TARGET_${MINEFADE_RUST_TARGET_TOKEN}_LINKER=${MINEFADE_RUST_LINKER}"
        ${CARGO_EXECUTABLE} build
        --manifest-path "${MINEFADE_RUST_MANIFEST}"
        --release --target "${MINEFADE_RUST_TARGET}"
    DEPENDS
        "${MINEFADE_RUST_MANIFEST}"
        "${MINEFADE_NATIVE_ROOT}/rust-core/src/lib.rs"
        "${MINEFADE_NATIVE_ROOT}/rust-core/src/render.rs"
        "${MINEFADE_NATIVE_ROOT}/rust-core/src/mod_graph.rs"
        "${MINEFADE_NATIVE_ROOT}/rust-core/src/mod_install.rs"
        "${MINEFADE_NATIVE_ROOT}/rust-core/include/minefade_core.h"
    WORKING_DIRECTORY "${MINEFADE_NATIVE_ROOT}"
    COMMENT "Building Minefade Rust gameplay/animation core for ${ANDROID_ABI}"
    VERBATIM
)
add_custom_target(minefade_rust_build DEPENDS "${MINEFADE_RUST_LIBRARY}")
add_library(minefade_rust_core STATIC IMPORTED GLOBAL)
set_target_properties(minefade_rust_core PROPERTIES IMPORTED_LOCATION "${MINEFADE_RUST_LIBRARY}")
include(FetchContent)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "Build third-party dependencies as static libraries" FORCE)

# RmlUi's default font engine uses FreeType. Disable optional decoders so the Android
# build remains self-contained and does not depend on zlib/png/harfbuzz system packages.
set(FT_DISABLE_ZLIB ON CACHE BOOL "Disable system zlib" FORCE)
set(FT_DISABLE_BZIP2 ON CACHE BOOL "Disable bzip2" FORCE)
set(FT_DISABLE_PNG ON CACHE BOOL "Disable PNG" FORCE)
set(FT_DISABLE_HARFBUZZ ON CACHE BOOL "Disable HarfBuzz" FORCE)
set(FT_DISABLE_BROTLI ON CACHE BOOL "Disable Brotli" FORCE)
set(SKIP_INSTALL_ALL ON CACHE BOOL "Skip FreeType install rules" FORCE)

FetchContent_Declare(
    freetype
    GIT_REPOSITORY https://github.com/freetype/freetype.git
    GIT_TAG VER-2-13-3
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(freetype)

if(TARGET freetype-interface AND NOT TARGET Freetype::Freetype)
    add_library(Freetype::Freetype ALIAS freetype-interface)
elseif(TARGET freetype AND NOT TARGET Freetype::Freetype)
    add_library(Freetype::Freetype ALIAS freetype)
endif()

set(RMLUI_SAMPLES OFF CACHE BOOL "Do not build desktop samples" FORCE)
set(RMLUI_FONT_ENGINE freetype CACHE STRING "Use FreeType for RmlUi text rendering" FORCE)
set(RMLUI_THIRDPARTY_CONTAINERS ON CACHE BOOL "Enable RmlUi optimized containers" FORCE)
set(RMLUI_PRECOMPILED_HEADERS OFF CACHE BOOL "Avoid PCH memory overhead on Android" FORCE)
set(RMLUI_COMPILER_OPTIONS OFF CACHE BOOL "Use parent project compiler options" FORCE)
set(RMLUI_WARNINGS_AS_ERRORS OFF CACHE BOOL "Do not fail third-party build on warnings" FORCE)
set(BUILD_TESTING OFF CACHE BOOL "Disable RmlUi tests" FORCE)

FetchContent_Declare(
    rmlui
    GIT_REPOSITORY https://github.com/mikke89/RmlUi.git
    GIT_TAG 6.3
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(rmlui)

if(NOT TARGET RmlUi::Core)
    message(FATAL_ERROR "RmlUi 6.3 did not provide the RmlUi::Core target")
endif()

add_library(minefade_native SHARED
    NativeEngine.cpp
    engine/Engine.cpp
    world/ProtectionManager.cpp
    render/WorldMeshRenderer.cpp
    render/FirstPersonRenderer.cpp
    game/Player.cpp
    entity/ModelLoader.cpp
    entity/ModelValidator.cpp
    entity/EntityDefinition.cpp
    entity/LegacyModelAdapter.cpp
    entity/Skeleton.cpp
    entity/AnimationController.cpp
    entity/EntityVisualSystem.cpp
    mods/JsonLite.cpp
    mods/ModContentRegistry.cpp
    world/VoxelWorld.cpp
    blocks/BlockRegistry.cpp
    ui/RmlUiOpenGLES.cpp
    ui/RmlUiRuntime.cpp
)

add_dependencies(minefade_native minefade_rust_build)

target_include_directories(minefade_native PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${MINEFADE_NATIVE_ROOT}/rust-core/include
)

target_compile_features(minefade_native PRIVATE cxx_std_20)
target_compile_options(minefade_native PRIVATE
    -Wall -Wextra -Wpedantic -Wconversion -Wshadow
    -ffunction-sections -fdata-sections
)
target_link_options(minefade_native PRIVATE -Wl,--gc-sections)

find_library(log-lib log REQUIRED)
find_library(android-lib android REQUIRED)
find_library(gles-lib GLESv3 REQUIRED)
find_library(m-lib m REQUIRED)

target_link_libraries(minefade_native PRIVATE
    minefade_rust_core
    RmlUi::Core
    Freetype::Freetype
    ${gles-lib}
    ${android-lib}
    ${log-lib}
    ${m-lib}
)

# The RmlUi dependency is pinned to 6.3 and FreeType to 2.13.3 for reproducible builds.
message(STATUS "Minefade: Rust gameplay core + C++20 GLES3/RmlUi 6.3 + FreeType 2.13.3")
