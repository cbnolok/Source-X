cmake_minimum_required(VERSION 3.19)
project(uofiles LANGUAGES CXX)

# uofiles: readers for the Ultima Online client data files (UOP packages, multis), with no dependency on Sphere.
#
# Two ways to use it:
#  - As its own project (the top-level CMakeLists): `uofiles` is a static library, and `uofiles_tests` its doctest
#    executable (UOFILES_BUILD_TESTS).
#  - Inside a larger build (Sphere: lib/CMakeLists.txt), with UOFILES_INTERFACE_SOURCES set: `uofiles` is an INTERFACE
#    target that carries the sources, so each consumer target compiles them with its own flags (runtime library,
#    sanitizers, warnings), and `uofiles_tests` carries the test sources for the consumer's doctest binary.
#
# zlib: UOFILES_ZLIB_TARGET names the target to link (empty: find_package(ZLIB)); UOFILES_ZLIB_SUBDIR_HEADER includes
#  it as <zlib/zlib.h> instead of <zlib.h> (Sphere's bundled copy).

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    set(UOFILES_TOP_LEVEL ON)
else()
    set(UOFILES_TOP_LEVEL OFF)
endif()

option(UOFILES_INTERFACE_SOURCES "Make uofiles an INTERFACE target carrying its sources" OFF)
option(UOFILES_BUILD_TESTS "Build the uofiles_tests executable" ${UOFILES_TOP_LEVEL})
option(UOFILES_ZLIB_SUBDIR_HEADER "Include zlib as <zlib/zlib.h>" OFF)
set(UOFILES_ZLIB_TARGET "" CACHE STRING "zlib target to link (empty: find_package(ZLIB))")
set(UOFILES_DOCTEST_SOURCE_DIR "" CACHE PATH "doctest source tree for uofiles_tests (empty: find_package(doctest))")

set(UOFILES_HEADERS
    ${CMAKE_CURRENT_SOURCE_DIR}/include/uofiles/binary_file.h
    ${CMAKE_CURRENT_SOURCE_DIR}/include/uofiles/detail/bytes.h
    ${CMAKE_CURRENT_SOURCE_DIR}/include/uofiles/error.h
    ${CMAKE_CURRENT_SOURCE_DIR}/include/uofiles/housing.h
    ${CMAKE_CURRENT_SOURCE_DIR}/include/uofiles/map.h
    ${CMAKE_CURRENT_SOURCE_DIR}/include/uofiles/multi.h
    ${CMAKE_CURRENT_SOURCE_DIR}/include/uofiles/uop_codec.h
    ${CMAKE_CURRENT_SOURCE_DIR}/include/uofiles/uop_hash.h
    ${CMAKE_CURRENT_SOURCE_DIR}/include/uofiles/uop_package.h
)
set(UOFILES_SOURCES
    ${CMAKE_CURRENT_SOURCE_DIR}/src/binary_file.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/error.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/housing.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/map_uop.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/multi_collection.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/multi_files.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/multi_mul.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/uop_codec.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/uop_hash.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/uop_package.cpp
)
set(UOFILES_TEST_SOURCES
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/codec_vectors.h
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_files.h
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/t_binary_file.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/t_housing.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/t_map_uop.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/t_multi_collection.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/t_multi_mul.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/t_multi_real.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/t_uop_codec.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/t_uop_hash.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/t_uop_package.cpp
)
# The consumer of the INTERFACE targets reads these to set source properties in its own directory.
if(NOT UOFILES_TOP_LEVEL)
    set(UOFILES_SOURCES ${UOFILES_SOURCES} PARENT_SCOPE)
    set(UOFILES_TEST_SOURCES ${UOFILES_TEST_SOURCES} PARENT_SCOPE)
endif()

if(UOFILES_INTERFACE_SOURCES)
    add_library(uofiles INTERFACE)
    target_sources(uofiles INTERFACE ${UOFILES_SOURCES} ${UOFILES_HEADERS})
    target_include_directories(uofiles INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/include)
    target_compile_features(uofiles INTERFACE cxx_std_20)
    if(UOFILES_ZLIB_SUBDIR_HEADER)
        target_compile_definitions(uofiles INTERFACE UOFILES_ZLIB_SUBDIR_HEADER)
    endif()
    # The consumer links zlib itself: linking an OBJECT zlib here too would add its objects twice.

    add_library(uofiles_tests INTERFACE)
    target_sources(uofiles_tests INTERFACE ${UOFILES_TEST_SOURCES})
    target_include_directories(uofiles_tests INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
    return()
endif()

if(UOFILES_ZLIB_TARGET)
    set(uofiles_zlib ${UOFILES_ZLIB_TARGET})
else()
    find_package(ZLIB REQUIRED)
    set(uofiles_zlib ZLIB::ZLIB)
endif()

set(CMAKE_CXX_EXTENSIONS OFF)
add_library(uofiles STATIC ${UOFILES_SOURCES} ${UOFILES_HEADERS})
target_include_directories(uofiles PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_features(uofiles PUBLIC cxx_std_20)
target_link_libraries(uofiles PRIVATE ${uofiles_zlib})
if(UOFILES_ZLIB_SUBDIR_HEADER)
    target_compile_definitions(uofiles PRIVATE UOFILES_ZLIB_SUBDIR_HEADER)
endif()
if(MSVC)
    target_compile_options(uofiles PRIVATE /W4 /WX /permissive-)
else()
    target_compile_options(uofiles PRIVATE -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Werror)
endif()

if(UOFILES_BUILD_TESTS)
    if(NOT TARGET doctest::doctest)
        if(UOFILES_DOCTEST_SOURCE_DIR)
            add_subdirectory(${UOFILES_DOCTEST_SOURCE_DIR} ${CMAKE_CURRENT_BINARY_DIR}/doctest EXCLUDE_FROM_ALL)
        else()
            find_package(doctest REQUIRED)
        endif()
    endif()
    add_executable(uofiles_tests ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_main.cpp ${UOFILES_TEST_SOURCES})
    target_include_directories(uofiles_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
    target_link_libraries(uofiles_tests PRIVATE uofiles doctest::doctest)
    if(MSVC)
        target_compile_options(uofiles_tests PRIVATE /W4 /WX /permissive-)
    else()
        target_compile_options(uofiles_tests PRIVATE -Wall -Wextra -Wpedantic -Wshadow -Werror)
        # Clang 21+ with -Wpedantic: the doctest macros use __COUNTER__, a C2y extension.
        include(CheckCXXCompilerFlag)
        check_cxx_compiler_flag("-Wc2y-extensions" UOFILES_HAS_WC2Y_EXTENSIONS)
        if(UOFILES_HAS_WC2Y_EXTENSIONS)
            target_compile_options(uofiles_tests PRIVATE -Wno-c2y-extensions)
        endif()
    endif()
    enable_testing()
    add_test(NAME uofiles_tests COMMAND uofiles_tests)
endif()
