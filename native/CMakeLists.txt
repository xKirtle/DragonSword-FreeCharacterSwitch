# FreeCharacterSwitch native part, built as a UE4SS C++ mod.
#
# Needs RE-UE4SS at the commit the game's UE4SS was built from (v4.0.0, 30afe5ff), with submodules.
# Configure from this folder:
#   cmake -B build -G "Visual Studio 17 2022" -A x64 -DRE_UE4SS_DIR=<path to your RE-UE4SS checkout>
#   cmake --build build --config Game__Shipping__Win64 --target FreeCharacterSwitchNative
# The DLL goes into the game as Mods/FreeCharacterSwitch/dlls/main.dll (tools/install.ps1 copies it).
cmake_minimum_required(VERSION 3.22)

if(NOT TARGET UE4SS)
    project(FreeCharacterSwitchNativeBuild)
    if(NOT RE_UE4SS_DIR)
        message(FATAL_ERROR "Set RE_UE4SS_DIR to a RE-UE4SS checkout (v4.0.0, 30afe5ff)")
    endif()
    add_subdirectory(${RE_UE4SS_DIR} RE-UE4SS)
endif()

add_library(FreeCharacterSwitchNative SHARED dllmain.cpp)
target_include_directories(FreeCharacterSwitchNative PRIVATE .)
target_link_libraries(FreeCharacterSwitchNative PUBLIC UE4SS)
set_target_properties(FreeCharacterSwitchNative PROPERTIES OUTPUT_NAME main)
target_link_options(FreeCharacterSwitchNative PRIVATE /PDBALTPATH:%_PDB%)
