cmake_minimum_required(VERSION 3.16)
project(netbird_reconnectd C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

add_executable(netbird-reconnectd netbird-reconnectd.c)

# macOS frameworks
find_library(IOKIT_FRAMEWORK IOKit)
find_library(COREFOUNDATION_FRAMEWORK CoreFoundation)

target_link_libraries(netbird-reconnectd
        ${IOKIT_FRAMEWORK}
        ${COREFOUNDATION_FRAMEWORK}
)

# Warnings
if (CMAKE_C_COMPILER_ID MATCHES "Clang|AppleClang|GNU")
    target_compile_options(netbird-reconnectd PRIVATE -Wall -Wextra -Wpedantic)
endif()
