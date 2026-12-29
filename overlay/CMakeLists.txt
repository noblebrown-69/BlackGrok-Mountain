cmake_minimum_required(VERSION 3.20)
project(blackgrok-mountain VERSION 0.9.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(FetchContent)

# ---- SDL2 -------------------------------------------------------------------
# Uses the system SDL2 when available (Linux: libsdl2-dev; Windows: vcpkg or an
# SDL2 install found through CMAKE_PREFIX_PATH). Otherwise downloads and builds
# SDL2 from source, so one plain "cmake" command works on a fresh machine.
option(BGM_FETCH_SDL2 "Always build SDL2 from source instead of using a system copy" OFF)
if(NOT BGM_FETCH_SDL2)
    find_package(SDL2 QUIET)
endif()
if(NOT SDL2_FOUND)
    message(STATUS "SDL2 not found; fetching SDL2 2.30.9")
    set(SDL_SHARED OFF CACHE BOOL "" FORCE)
    set(SDL_STATIC ON CACHE BOOL "" FORCE)
    set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
    if(WIN32)
        set(SDL_FORCE_STATIC_VCRT ON CACHE BOOL "" FORCE)
    endif()
    FetchContent_Declare(sdl2_src
        URL https://github.com/libsdl-org/SDL/releases/download/release-2.30.9/SDL2-2.30.9.tar.gz
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
    FetchContent_MakeAvailable(sdl2_src)
endif()

# ---- Dear ImGui -------------------------------------------------------------
set(BGM_IMGUI_VERSION "1.91.9b" CACHE STRING "Dear ImGui version to fetch")
FetchContent_Declare(imgui
    URL https://github.com/ocornut/imgui/archive/refs/tags/v${BGM_IMGUI_VERSION}.tar.gz
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(imgui)

add_library(bgm_imgui STATIC
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_sdl2.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_opengl3.cpp)
target_include_directories(bgm_imgui PUBLIC ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends)

if(TARGET SDL2::SDL2)
    target_link_libraries(bgm_imgui PUBLIC SDL2::SDL2)
elseif(TARGET SDL2::SDL2-static)
    target_link_libraries(bgm_imgui PUBLIC SDL2::SDL2-static)
elseif(TARGET SDL2-static)
    target_link_libraries(bgm_imgui PUBLIC SDL2-static)
    target_include_directories(bgm_imgui PUBLIC ${sdl2_src_SOURCE_DIR}/include)
else()
    target_include_directories(bgm_imgui PUBLIC ${SDL2_INCLUDE_DIRS})
    target_link_libraries(bgm_imgui PUBLIC ${SDL2_LIBRARIES})
endif()

# ---- OpenGL -----------------------------------------------------------------
find_package(OpenGL REQUIRED)

add_executable(blackgrok-mountain
    src/main.cpp
    src/hud.cpp
    src/saved_vars.cpp
    src/combat_log.cpp
    src/chat_bridge.cpp
    src/answers_writer.cpp
    src/bot_router.cpp
    src/discord_client.cpp
    src/http_client.cpp
    src/wow_paths.cpp
    src/wow_lookup.cpp
    src/watcher.cpp
    src/hotkey.cpp
    src/wow_process.cpp
    src/dock.cpp
    src/pixel_bridge.cpp
    src/pixel_capture.cpp)
target_compile_definitions(blackgrok-mountain PRIVATE BGM_VERSION="${PROJECT_VERSION}")
target_link_libraries(blackgrok-mountain PRIVATE bgm_imgui OpenGL::GL)

# ---- HTTP: libcurl on Linux, WinHTTP (system DLL) on Windows -----------------
if(WIN32)
    target_sources(blackgrok-mountain PRIVATE windows/blackgrok-mountain.rc)
    target_compile_definitions(blackgrok-mountain PRIVATE NOMINMAX _CRT_SECURE_NO_WARNINGS SDL_MAIN_HANDLED)
    target_link_libraries(blackgrok-mountain PRIVATE winhttp ws2_32)
    # Static runtime keeps the portable .exe free of redistributable DLLs.
    set_property(TARGET blackgrok-mountain bgm_imgui PROPERTY
        MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
else()
    find_package(CURL REQUIRED)
    find_package(Threads REQUIRED)
    target_link_libraries(blackgrok-mountain PRIVATE CURL::libcurl Threads::Threads ${CMAKE_DL_LIBS})
endif()

if(MSVC)
    target_compile_options(blackgrok-mountain PRIVATE /W4 /utf-8)
    target_compile_options(bgm_imgui PRIVATE /W0)
else()
    target_compile_options(blackgrok-mountain PRIVATE -Wall -Wextra -Wpedantic)
    target_compile_options(bgm_imgui PRIVATE -w)
endif()

install(TARGETS blackgrok-mountain RUNTIME DESTINATION bin)
