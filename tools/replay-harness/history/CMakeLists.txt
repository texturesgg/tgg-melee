# The gate's netplay history check (gate.sh): builds test.history against the tree's SDK, with
# tgg.netplay's API header from the mods checkout:
#   cmake -S . -B build -G Ninja -DTGG_SDK=<tree>/build/tgg-melee-sdk -DNETPLAY_INCLUDE=<mods>/netplay/include
cmake_minimum_required(VERSION 3.25)
project(test.history LANGUAGES C)

set(TGG_SDK "" CACHE PATH "tgg-melee's mod SDK")
set(NETPLAY_INCLUDE "" CACHE PATH "tgg.netplay's include/")
if(NOT TGG_SDK OR NOT NETPLAY_INCLUDE)
    message(FATAL_ERROR "Set TGG_SDK and NETPLAY_INCLUDE")
endif()
include("${TGG_SDK}/TggMod.cmake")
tgg_use_sdk("${TGG_SDK}")
include_directories("${NETPLAY_INCLUDE}")
tgg_add_mod(test.history)
