cmake_minimum_required(VERSION 3.16)

project(daemon LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

add_executable(daemon
    src/main.c
    src/file_scan.c
    src/file_processing.c
    src/snapshot_diff.c
    src/snapshot_restore.c
    src/monitor_timer.c
    src/monitor.c
    src/monitor_control.c
    src/daemonize.c
)
target_include_directories(daemon PRIVATE include)

if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(daemon PRIVATE -Wall -Wextra -Wpedantic)
endif()
