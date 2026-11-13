# musl 1.2.5's double math (git.musl-libc.org 0784374d5), the functions Luau's
# math library needs, for the scripting spike: the C libraries' differ
# between Linux, Windows and macOS, these give the same bits on all three.
# prefix.h renames them (tgg_libm_*) and turns off the fused path.
file(GLOB TGG_LIBM_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/*.c)
add_library(tgg_libm STATIC ${TGG_LIBM_SOURCES})
target_include_directories(tgg_libm PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/internal ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_include_directories(tgg_libm PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(tgg_libm PRIVATE -include ${CMAKE_CURRENT_SOURCE_DIR}/prefix.h
    -ffp-contract=off -fno-fast-math -std=c99 -w)
if(CMAKE_C_COMPILER_ID STREQUAL "GNU")
    target_compile_options(tgg_libm PRIVATE -fno-tree-vectorize)
endif()
