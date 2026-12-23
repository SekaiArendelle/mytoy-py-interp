cmake_minimum_required(VERSION 3.25)
project(mytoy-py-interp VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

add_library(mytoy STATIC src/lexer.cpp src/parser.cpp src/runtime.cpp)
target_include_directories(mytoy PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_compile_features(mytoy PUBLIC cxx_std_23)

option(MYTOY_BUILD_CLI "Build the interpreter command line" ON)
option(BUILD_TESTING "Build standalone tests" ON)

# Git Bash may put an incompatible libstdc++ DLL ahead of the compiler's runtime.
if(MINGW AND CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    add_link_options(-static-libgcc -static-libstdc++)
endif()

if(MYTOY_BUILD_CLI)
    add_subdirectory(cli)
endif()

if(BUILD_TESTING)
    enable_testing()
    add_subdirectory(tests)
endif()
