# =============================================================================
# Star Wars Episode I: Racer - static recompilation host (32-bit, MSVC or clang-cl x86, on
# pcrecomp's runtime/native32)
#
#   py -3 tools/catalog.py && py -3 run_lift.py   # -> src/recomp/gen/
#   build.cmd                # vcvarsall amd64_x86 + CMake + Ninja -> build/swracer.exe
#   build\swracer.exe         # dry run: map and bind SWEP1RCR.EXE
# =============================================================================
cmake_minimum_required(VERSION 3.20)
# The C runtime linked in: a test VM has no 32-bit VC++ redistributable.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
project(swracer C)

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
  message(FATAL_ERROR "the host must be 32-bit: use build.cmd (vcvarsall amd64_x86)")
endif()
if(NOT MSVC)
  message(FATAL_ERROR "runtime/native32 is MSVC x86 inline assembly (MSVC or clang-cl)")
endif()
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()

set(PCRECOMP "${CMAKE_SOURCE_DIR}/../pcrecomp" CACHE PATH "pcrecomp checkout")
option(PCRECOMP_GEN_OPT "optimise the generated C" ON)
include(${PCRECOMP}/cmake/pcrecomp_gen.cmake)

add_executable(swracer
  src/runtime/host.c
  src/runtime/sound.c
  src/runtime/input.c
  src/runtime/wide.c
  ${PCRECOMP}/runtime/native32/native32.c
  ${PCRECOMP}/runtime/native32/modules32.c
  ${PCRECOMP}/runtime/recomp32/image_loader.c
  ${PCRECOMP}/runtime/recomp32/recomp_trace.c
)
# The generated C at /O1 (-DPCRECOMP_GEN_OPT=OFF for /Od).
pcrecomp_gen_sources(swracer OPTIONS /O1)
target_include_directories(swracer PRIVATE
  src/runtime src/recomp/gen ${PCRECOMP}/runtime ${PCRECOMP}/runtime/native32 ${PCRECOMP}/runtime/recomp32)
# RECOMP_RETADDR=0u: a stack imbalance during bring-up leaks a harmless 0, not
# 0xDEAD0000 into a size argument (forcecommander).
# RECOMP_YIELD_EVERY: Smush.dll waits for its own timer thread in a loop that
# makes no native call; at the default (0x10000) the movies ran at a third.
target_compile_definitions(swracer PRIVATE RECOMP_RETADDR=0u RECOMP_YIELD_EVERY=0x100u _CRT_SECURE_NO_WARNINGS
                                          RECOMP_FLAT_MEMORY RECOMP_LOCAL_REGS)
# Linked high and not relocatable, so SWEP1RCR.EXE's 0x00400000..0x00ED0000 and
# 0x20000000..0x23000000 (its DLLs) are free. /NXCOMPAT is load-bearing: a native call into
# guest code faults, and that fault is the callback trampoline.
target_link_options(swracer PRIVATE /BASE:0x60000000 /FIXED:NO /DYNAMICBASE:NO
                                   /NXCOMPAT /LARGEADDRESSAWARE /STACK:0x40000 /MANIFESTUAC:NO)
set_source_files_properties(src/runtime/host.c PROPERTIES COMPILE_OPTIONS "/W3")
# Direct3D 6 on Direct3D 11 (pcrecomp gpu3d/d3d6): WARP on a VM, any GPU.
include(${PCRECOMP}/cmake/pcrecomp_gpu3d.cmake)
pcrecomp_gpu3d(swracer)
include(${PCRECOMP}/cmake/pcrecomp_present.cmake)
pcrecomp_present(swracer)         # the window: F10, F11, the ini, the pad
target_link_libraries(swracer PRIVATE user32 gdi32 kernel32 advapi32 winmm ole32)

option(SWRACER_TRACE "record a ring buffer of lifted function entries" OFF)
if(SWRACER_TRACE)
  target_compile_definitions(swracer PRIVATE RECOMP_TRACE=1)
endif()
