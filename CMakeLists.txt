cmake_minimum_required(VERSION 3.20)
project(bzoom LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(WIN32)
    enable_language(RC)
endif()

add_executable(bzoom WIN32 src/main.cpp)

if(WIN32)
    target_include_directories(bzoom PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_sources(bzoom PRIVATE src/bzoom.rc)
endif()

target_link_libraries(bzoom PRIVATE user32 gdi32 shell32 ole32 propsys shlwapi uuid)

# The Magnification API is loaded dynamically at runtime
# (LoadLibrary/GetProcAddress), so no SDK import lib is needed.

if(MSVC)
    target_compile_options(bzoom PRIVATE /W4 /permissive-)
endif()
