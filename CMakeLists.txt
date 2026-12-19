cmake_minimum_required(VERSION 3.25)
project(Yoizentra VERSION 6.0 LANGUAGES CXX RC)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

option(YOIZENTRA_TESTS "Build the self-test console app" ON)

set(YOIZENTRA_DEFS UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0A00 WINVER=0x0A00 _CRT_SECURE_NO_WARNINGS)
set(YOIZENTRA_OPTS /utf-8 /W3 /permissive- /Zc:__cplusplus /EHsc /bigobj /MP /wd4100)

file(GLOB_RECURSE CORE_SOURCES CONFIGURE_DEPENDS
    src/core/*.cpp src/core/*.h
    src/net/*.cpp src/net/*.h
    src/media/*.cpp src/media/*.h
    src/lyrics/*.cpp src/lyrics/*.h
    src/discord/*.cpp src/discord/*.h
    src/sharing/*.cpp src/sharing/*.h
    src/wrapped/*.cpp src/wrapped/*.h
    src/games/*.cpp src/games/*.h
    src/tiktok/*.cpp src/tiktok/*.h)
add_library(yoizentra_core STATIC ${CORE_SOURCES})
target_include_directories(yoizentra_core PUBLIC src)
target_compile_definitions(yoizentra_core PUBLIC ${YOIZENTRA_DEFS})
target_compile_options(yoizentra_core PRIVATE ${YOIZENTRA_OPTS})
target_link_libraries(yoizentra_core PUBLIC winhttp windowsapp bcrypt shlwapi shell32 ole32)

file(GLOB_RECURSE APP_SOURCES CONFIGURE_DEPENDS
    src/platform/*.cpp src/platform/*.h
    src/gfx/*.cpp src/gfx/*.h
    src/ui/*.cpp src/ui/*.h
    src/app/*.cpp src/app/*.h
    src/main.cpp)
add_executable(Yoizentra WIN32 ${APP_SOURCES} assets/yoizentra.rc)
target_compile_options(Yoizentra PRIVATE ${YOIZENTRA_OPTS})
target_link_libraries(Yoizentra PRIVATE yoizentra_core d2d1 dwrite windowscodecs dwmapi shcore comctl32 uxtheme
    gdi32 user32 shell32 ole32 imm32 mfplat mfreadwrite mfuuid xaudio2)
target_include_directories(Yoizentra PRIVATE third_party/webview2/include)
target_link_libraries(Yoizentra PRIVATE ${CMAKE_SOURCE_DIR}/third_party/webview2/lib/x64/WebView2LoaderStatic.lib
    version advapi32)
target_link_options(Yoizentra PRIVATE /MANIFEST:NO)
set_target_properties(Yoizentra PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR} OUTPUT_NAME Yoizentra)

if(YOIZENTRA_TESTS)
    add_executable(yoizentra_tests tests/selftest.cpp)
    target_compile_options(yoizentra_tests PRIVATE ${YOIZENTRA_OPTS})
    target_link_libraries(yoizentra_tests PRIVATE yoizentra_core)
endif()
