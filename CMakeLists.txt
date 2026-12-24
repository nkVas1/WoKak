cmake_minimum_required(VERSION 3.20)

project(WoKak
    VERSION 0.1.0
    DESCRIPTION "Zero-chrome native Windows 11 floating card for sketches and notes"
    LANGUAGES CXX
)

if(NOT WIN32)
    message(FATAL_ERROR "WoKak targets Windows 11 (Win32 / Direct3D 11 / DirectComposition).")
endif()

option(WKAK_BUILD_TESTS "Build standalone C++ unit tests for wkak_core" ON)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Shared strict compiler options
add_library(wkak_compile_options INTERFACE)
if(MSVC)
    target_compile_options(wkak_compile_options INTERFACE
        /W4
        /permissive-
        /utf-8
        /EHsc
        /Zc:preprocessor
    )
    target_compile_definitions(wkak_compile_options INTERFACE
        UNICODE
        _UNICODE
        WIN32_LEAN_AND_MEAN
        NOMINMAX
        _WIN32_WINNT=0x0A00
        WINVER=0x0A00
    )
endif()

# ---------------------------------------------------------------------------
# Pure domain library (ZERO Win32 headers, unit-testable)
# ---------------------------------------------------------------------------
add_library(wkak_core STATIC
    src/core/Math.hpp
    src/core/Document.hpp
    src/core/Document.cpp
    src/core/InkBuilder.hpp
    src/core/InkBuilder.cpp
)
target_include_directories(wkak_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(wkak_core PUBLIC wkak_compile_options)

# ---------------------------------------------------------------------------
# GPU Rendering library (D3D11 + DXGI + D2D1 + DirectWrite + DirectComposition)
# ---------------------------------------------------------------------------
add_library(wkak_render STATIC
    src/platform/ComPtr.hpp
    src/render/GraphicsDevice.hpp
    src/render/GraphicsDevice.cpp
    src/render/CoreOrbShader.hpp
    src/render/CoreOrbShader.cpp
    src/render/CanvasRenderer.hpp
    src/render/CanvasRenderer.cpp
)
target_include_directories(wkak_render PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(wkak_render PUBLIC
    wkak_core
    d3d11
    d3dcompiler
    dxgi
    d2d1
    dwrite
    dcomp
    uuid
)

# ---------------------------------------------------------------------------
# Native Windows 11 application executable
# ---------------------------------------------------------------------------
add_executable(WoKak WIN32
    src/main.cpp
    src/platform/App.hpp
    src/platform/App.cpp
    src/platform/OverlayWindow.hpp
    src/platform/OverlayWindow.cpp
    assets/wkak.rc
    assets/app.manifest
)
target_include_directories(WoKak PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(WoKak PRIVATE
    wkak_render
    dwmapi
    user32
    shell32
    gdi32
    ole32
)

# ---------------------------------------------------------------------------
# Unit tests
# ---------------------------------------------------------------------------
if(WKAK_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()