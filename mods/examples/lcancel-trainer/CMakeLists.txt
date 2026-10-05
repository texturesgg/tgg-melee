# Builds this mod against tgg-melee's SDK:
#   cmake -S . -B build -DTGG_SDK=<tgg-melee build>/tgg-melee-sdk
cmake_minimum_required(VERSION 3.25)
project(lcancel-trainer LANGUAGES C)

set(TGG_SDK "" CACHE PATH "tgg-melee's mod SDK")
include("${TGG_SDK}/TggMod.cmake")
tgg_use_sdk("${TGG_SDK}")
tgg_add_mod(lcancel-trainer)
