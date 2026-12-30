# Euclid for phones and tablets (desktop build: for working on it and for snapshots of the screens).
# The Android build is the Projucer project (Euclid.jucer) with the engine prebuilt by android/build-engine.sh.
cmake_minimum_required(VERSION 3.22)
project(EuclidApp VERSION 0.1.0)
set(CMAKE_CXX_STANDARD 17)

set(JUCE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../juce CACHE PATH "JUCE")
set(EUCLID_CORE ${CMAKE_CURRENT_SOURCE_DIR}/../core CACHE PATH "Euclid core")
add_subdirectory(${JUCE_DIR} juce)
add_subdirectory(${EUCLID_CORE} euclid-core)

juce_add_gui_app(Euclid PRODUCT_NAME "Euclid" COMPANY_NAME "Collective Unconscious" BUNDLE_ID studio.c-u.euclid)
juce_generate_juce_header(Euclid)
target_sources(Euclid PRIVATE Source/Main.cpp Source/App.cpp Source/Look.cpp Source/Widgets.cpp Source/Panels.cpp Source/Screen.cpp Source/Midi.cpp Source/LinkSync.cpp Source/Everything.cpp Source/Export.cpp Source/Crash.cpp Source/Phone.cpp Source/KeyRows.cpp Source/KeyPages.cpp Source/WhatMoves.cpp Source/ScreenKeys.cpp Source/Sounds.cpp Source/WaveView.cpp Source/Credits.cpp Source/ExportPage.cpp Source/AudioPage.cpp Source/PartStrip.cpp Source/Lists.cpp Source/SongView.cpp Source/Blocks.cpp Source/LiveView.cpp Source/LineView.cpp
  ../ui/Theme.cpp ../ui/RingsView.cpp ../ui/ScopeView.cpp ../ui/OscOut.cpp ../ui/CardMenu.cpp ../ui/LivingKey.cpp)
target_include_directories(Euclid PRIVATE ../ui)   # the screens shared with the plugin

file(GLOB KITS CONFIGURE_DEPENDS Resources/kits/*.wav)
file(GLOB PRESETS CONFIGURE_DEPENDS Resources/presets/*.json)
set(CREDITS Resources/credits.txt)
if(DEFINED EUCLID_LINK AND NOT EUCLID_LINK)   # (About as in the store version, made by the same script)
  execute_process(COMMAND python3 android/store.py . ${CMAKE_CURRENT_BINARY_DIR}/store WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR} COMMAND_ERROR_IS_FATAL ANY OUTPUT_QUIET)
  set(CREDITS ${CMAKE_CURRENT_BINARY_DIR}/store/credits.txt)
endif()
juce_add_binary_data(EuclidData SOURCES
  Resources/fonts/SpaceMono-Regular.ttf Resources/fonts/SpaceMono-Bold.ttf Resources/fonts/BebasNeue-Regular.ttf Resources/dx7.bin ${CREDITS} ${PRESETS} ${KITS}
  ../ui/fonts/Inter-Medium.ttf ../ui/fonts/Inter-SemiBold.ttf ../ui/fonts/Inter-ExtraBold.ttf ../ui/fonts/InterTight-Black.ttf
  ../ui/fonts/IBMPlexMono-Regular.ttf ../ui/fonts/IBMPlexMono-Medium.ttf ../ui/fonts/IBMPlexMono-SemiBold.ttf)

target_compile_definitions(Euclid PRIVATE EUCLID_TEST_PATTERNS="${CMAKE_CURRENT_SOURCE_DIR}/tests/patterns")   # patterns that only the checks use, where there are any
target_compile_definitions(Euclid PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_MP3AUDIOFORMAT=1 JUCE_USE_CURL=0 JUCE_APPLICATION_NAME_STRING="$<TARGET_PROPERTY:Euclid,JUCE_PRODUCT_NAME>"
  JUCE_APPLICATION_VERSION_STRING="$<TARGET_PROPERTY:Euclid,JUCE_VERSION>")
option(EUCLID_LINK "Ableton Link in it (off: as the store version)" ON)
if(EUCLID_LINK)
  set(LINK_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../link CACHE PATH "Ableton Link")
  target_include_directories(Euclid PRIVATE ${LINK_DIR}/include ${LINK_DIR}/modules/asio-standalone/asio/include)
else()
  target_compile_definitions(Euclid PRIVATE EUCLID_LINK=0)
endif()
target_link_libraries(Euclid PRIVATE EuclidData euclid_sound
  juce::juce_gui_extra juce::juce_audio_utils juce::juce_osc juce::juce_audio_devices juce::juce_audio_formats
  juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
