cmake_minimum_required(VERSION 3.16)
project(ExternalSortingCPP LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

add_executable(external_sorting
    src/main.cpp
    src/generate_logs.cpp
    src/in_memory_sort.cpp
    src/external_sort.cpp
    src/k_way_merge.cpp
    src/benchmark.cpp
    src/validation.cpp
)

target_include_directories(external_sorting PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)

if(MSVC)
    target_compile_options(external_sorting PRIVATE /W4 /O2)
else()
    target_compile_options(external_sorting PRIVATE -Wall -Wextra -Wpedantic -O2)
endif()
