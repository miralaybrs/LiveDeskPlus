cmake_minimum_required(VERSION 3.20)
project(LiveDeskPlus VERSION 1.2 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(SOURCES
    src/main.cpp
    src/core/DesktopWindow.cpp
    src/core/TrayIcon.cpp
    src/core/ControlPanel.cpp
    src/core/ConfigManager.cpp
    src/core/PerformanceGuard.cpp
    src/graphics/DX11Renderer.cpp
    src/graphics/PingPongBuffer.cpp
    src/graphics/ShaderManager.cpp
    src/graphics/TextureLoader.cpp
    src/graphics/ClockOverlay.cpp
    src/input/MouseTracker.cpp
    src/input/AudioAnalyzer.cpp
)

set(HEADERS
    src/core/DesktopWindow.h
    src/core/TrayIcon.h
    src/core/ControlPanel.h
    src/core/ConfigManager.h
    src/core/PerformanceGuard.h
    src/graphics/DX11Renderer.h
    src/graphics/PingPongBuffer.h
    src/graphics/ShaderManager.h
    src/graphics/TextureLoader.h
    src/graphics/ClockOverlay.h
    src/input/MouseTracker.h
    src/input/AudioAnalyzer.h
)

add_executable(LiveDeskPlus WIN32 ${SOURCES} ${HEADERS})

target_include_directories(LiveDeskPlus PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_compile_definitions(LiveDeskPlus PRIVATE
    UNICODE
    _UNICODE
    NOMINMAX
    WIN32_LEAN_AND_MEAN
    _CRT_SECURE_NO_WARNINGS
)

if(MSVC)
    target_compile_options(LiveDeskPlus PRIVATE
        /W4
        /permissive-
        /Zc:__cplusplus
        /utf-8
    )
elseif(MINGW)
    target_compile_options(LiveDeskPlus PRIVATE
        -Wall
        -Wextra
        -municode
    )
    target_link_options(LiveDeskPlus PRIVATE
        -municode
        -mwindows
        -static
    )
endif()

# Link native Windows libraries only
target_link_libraries(LiveDeskPlus PRIVATE
    d3d11
    dxgi
    d3dcompiler
    d2d1
    dwrite
    user32
    gdi32
    shell32
    advapi32
    ole32
    avrt
    windowscodecs
    comdlg32
)

# Copy shaders/ and wallpapers/ directories next to the compiled executable automatically
add_custom_command(TARGET LiveDeskPlus POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/shaders"
        "$<TARGET_FILE_DIR:LiveDeskPlus>/shaders"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/wallpapers"
        "$<TARGET_FILE_DIR:LiveDeskPlus>/wallpapers"
    COMMENT "Copying HLSL shaders and wallpapers to output directory..."
)
