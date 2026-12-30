cmake_minimum_required(VERSION 3.16)
project(euclid_core CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# the core: no dependencies beyond the bundled JSON header (nlohmann/json, MIT)
add_library(euclid_core STATIC src/engine.cpp src/state.cpp src/save.cpp src/host.cpp src/mod.cpp src/gen.cpp src/edit.cpp src/live.cpp src/parts.cpp src/motion.cpp)
target_include_directories(euclid_core PUBLIC include)
if (MSVC)
  target_compile_options(euclid_core PRIVATE /W4 /fp:precise)
  target_compile_definitions(euclid_core PRIVATE _USE_MATH_DEFINES)
else()
  target_compile_options(euclid_core PRIVATE -Wall -Wextra -ffp-contract=off)   # no fused multiply-add: same doubles as JavaScript
endif()


# ----- the sound engine: everything that makes sound in the web app (src/js/2*.js and its audio thread) -----
set(MI ${CMAKE_CURRENT_SOURCE_DIR}/third_party/mi)
file(GLOB MI_PLAITS ${MI}/plaits/dsp/*.cc ${MI}/plaits/dsp/*/*.cc)
set(MI_SOURCES ${MI_PLAITS} ${MI}/plaits/resources.cc
  ${MI}/braids/macro_oscillator.cc ${MI}/braids/analog_oscillator.cc ${MI}/braids/digital_oscillator.cc ${MI}/braids/resources.cc
  ${MI}/beads/dsp/processor.cc ${MI}/beads/dsp/synth.cc ${MI}/beads/dsp/trigger_generator.cc ${MI}/beads/dsp/delay_controller.cc
  ${MI}/beads/dsp/delay_clock.cc ${MI}/beads/dsp/mu_law.cc ${MI}/beads/resources.cc
  ${MI}/rings/dsp/part.cc ${MI}/rings/dsp/resonator.cc ${MI}/rings/dsp/string.cc ${MI}/rings/dsp/fm_voice.cc ${MI}/rings/resources.cc
  ${MI}/warps/dsp/modulator.cc ${MI}/warps/dsp/oscillator.cc ${MI}/warps/dsp/vocoder.cc ${MI}/warps/dsp/filter_bank.cc ${MI}/warps/resources.cc
  ${MI}/stmlib/utils/random.cc ${MI}/stmlib/dsp/units.cc ${MI}/stmlib/dsp/atan.cc)
add_library(euclid_mi STATIC ${MI_SOURCES} sound/src/mi_plaits.cpp sound/src/mi_braids.cpp sound/src/mi_beads.cpp sound/src/mi_rings_warps.cpp)
target_include_directories(euclid_mi PUBLIC sound/include PRIVATE ${MI})
target_compile_definitions(euclid_mi PRIVATE TEST NDEBUG)
if (NOT MSVC)
  set(MI_OPT "-O2" CACHE STRING "optimisation for the Mutable code")
  target_compile_options(euclid_mi PRIVATE ${MI_OPT} -ffp-contract=off -fwrapv -w -include cstdlib)   # -fwrapv: integer overflow wraps, as in WebAssembly
endif()
add_library(euclid_sound STATIC sound/src/plaits_data.cpp sound/src/synth.cpp sound/src/procs.cpp sound/src/wa.cpp sound/src/voices.cpp sound/src/master.cpp sound/src/sound.cpp sound/src/presets.cpp)
target_include_directories(euclid_sound PUBLIC sound/include)
target_link_libraries(euclid_sound PUBLIC euclid_core euclid_mi)
if (NOT MSVC)
  target_compile_options(euclid_sound PRIVATE -Wall -Wextra -ffp-contract=off)
endif()
