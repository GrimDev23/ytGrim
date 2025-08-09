cmake_minimum_required(VERSION 3.15)

project(yt2mp4 VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_executable(yt2mp4
    src/main.cpp
)

if (MSVC)
    target_compile_options(yt2mp4 PRIVATE /W4 /permissive-)
else()
    target_compile_options(yt2mp4 PRIVATE -Wall -Wextra -Wpedantic)
endif()

# Windows GUI target
if (WIN32)
    add_executable(yt2mp4_gui WIN32
        src/gui_main.cpp
    )
    if (MSVC)
        target_compile_options(yt2mp4_gui PRIVATE /W4 /permissive-)
    else()
        target_compile_options(yt2mp4_gui PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    target_link_libraries(yt2mp4_gui PRIVATE ole32 shell32 comctl32)
endif()


