# Luau 0.746 (luau-lang/luau 12a6ba758), vendored: the VM and the compiler
# only, no JIT. Our patches are marked "tgg" and listed in TGG-PATCHES.md.
# Built with the game's float flags, so no compiler fuses or vectorizes
# arithmetic differently on another platform.
cmake_minimum_required(VERSION 3.20)

file(GLOB TGG_LUAU_COMMON_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/Common/src/*.cpp ${CMAKE_CURRENT_SOURCE_DIR}/Ast/src/*.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Bytecode/src/*.cpp ${CMAKE_CURRENT_SOURCE_DIR}/Compiler/src/*.cpp)
file(GLOB TGG_LUAU_VM_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/VM/src/*.cpp)

add_library(tgg_luau STATIC ${TGG_LUAU_COMMON_SOURCES} ${TGG_LUAU_VM_SOURCES})
target_compile_features(tgg_luau PUBLIC cxx_std_17)
target_include_directories(tgg_luau PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/Common/include
    ${CMAKE_CURRENT_SOURCE_DIR}/Ast/include
    ${CMAKE_CURRENT_SOURCE_DIR}/Bytecode/include
    ${CMAKE_CURRENT_SOURCE_DIR}/Compiler/include
    ${CMAKE_CURRENT_SOURCE_DIR}/VM/include)
target_include_directories(tgg_luau PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/VM/src)
target_compile_options(tgg_luau PRIVATE -ffp-contract=off -fno-fast-math -w)
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(tgg_luau PRIVATE -fno-tree-vectorize)
endif()
