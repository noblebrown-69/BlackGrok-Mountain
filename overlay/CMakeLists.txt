cmake_minimum_required(VERSION 3.20)
project(blackgrok-mountain VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_executable(blackgrok-mountain src/main.cpp)
target_compile_definitions(blackgrok-mountain PRIVATE
    BGM_VERSION="${PROJECT_VERSION}")

if(MSVC)
    target_compile_options(blackgrok-mountain PRIVATE /W4 /utf-8)
else()
    target_compile_options(blackgrok-mountain PRIVATE -Wall -Wextra -Wpedantic)
endif()

# Static runtime on Windows keeps the portable .exe free of redistributable DLLs.
if(WIN32)
    set_property(TARGET blackgrok-mountain PROPERTY
        MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

install(TARGETS blackgrok-mountain RUNTIME DESTINATION bin)
