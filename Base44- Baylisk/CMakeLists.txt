cmake_minimum_required(VERSION 3.20)
project(Basylisk VERSION 1.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Threads REQUIRED)
option(BASYLISK_NATIVE "Optimize for the CPU used to build the engine" OFF)

add_executable(Basylisk
    src/main.cpp
    src/bitboard.cpp
    src/movegen.cpp
    src/position.cpp
    src/tt.cpp
    src/eval.cpp
    src/search.cpp
    src/uci.cpp
    src/nnue.cpp
    src/tbprobe.cpp
    src/book.cpp
    src/params.cpp
    src/perft.cpp
)

# Fathom (Syzygy probing) is plain C; compile it into the engine target.
set_source_files_properties(external/Fathom-master/src/tbprobe.c PROPERTIES LANGUAGE C)
target_sources(Basylisk PRIVATE external/Fathom-master/src/tbprobe.c)
target_include_directories(Basylisk PRIVATE external/Fathom-master/src)
target_link_libraries(Basylisk PRIVATE Threads::Threads)

if(MSVC)
    target_compile_options(Basylisk PRIVATE /O2 /W4 /GL)
    target_link_options(Basylisk PRIVATE /LTCG)
else()
    target_compile_options(Basylisk PRIVATE -O3 -Wall -Wextra -Wpedantic)
    if(BASYLISK_NATIVE)
        target_compile_options(Basylisk PRIVATE -march=native)
    endif()
endif()

include(CTest)
if(BUILD_TESTING)
    add_test(NAME perft COMMAND Basylisk --perft)
endif()
