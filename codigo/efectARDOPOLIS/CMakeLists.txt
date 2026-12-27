cmake_minimum_required(VERSION 3.22)
project(efectARDOPOLIS VERSION 0.3.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>") # no necesita instalar runtimes
file(TO_CMAKE_PATH "$ENV{USERPROFILE}" HOME_DIR)
set(JUCE_DIR "${HOME_DIR}/tools/JUCE" CACHE PATH "Carpeta de JUCE 9.0.7")
add_subdirectory(${JUCE_DIR} JUCE)
if(MSVC)
  add_compile_options(/utf-8)
endif()

file(GLOB ASSETS CONFIGURE_DEPENDS Assets/*.png)
juce_add_binary_data(ArdoAssets SOURCES ${ASSETS})
set(PLUGIN_SOURCES Source/PluginProcessor.cpp Source/PluginEditor.cpp Source/FxEngine.cpp)
set(COMMON_DEFS JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)

juce_add_plugin(efectARDOPOLIS
  COMPANY_NAME "ARDOPOLIS" BUNDLE_ID com.ardopolis.efectardopolis
  PLUGIN_MANUFACTURER_CODE Ardo PLUGIN_CODE Efa1
  FORMATS VST3 PRODUCT_NAME "efectARDOPOLIS" VST3_CATEGORIES Fx
  IS_SYNTH FALSE NEEDS_MIDI_INPUT FALSE NEEDS_MIDI_OUTPUT FALSE
  COPY_PLUGIN_AFTER_BUILD FALSE)
target_sources(efectARDOPOLIS PRIVATE ${PLUGIN_SOURCES})
target_compile_definitions(efectARDOPOLIS PUBLIC ${COMMON_DEFS})
target_link_libraries(efectARDOPOLIS PRIVATE ArdoAssets juce::juce_audio_utils
  PUBLIC juce::juce_recommended_config_flags)

# Pruebas: compila el mismo codigo y ademas carga el .vst3 real como lo haria un DAW.
juce_add_console_app(ArdoTests PRODUCT_NAME "ArdoTests")
target_sources(ArdoTests PRIVATE Tests/Tests.cpp ${PLUGIN_SOURCES})
target_compile_definitions(ArdoTests PRIVATE ${COMMON_DEFS} JUCE_PLUGINHOST_VST3=1)
target_link_libraries(ArdoTests PRIVATE ArdoAssets juce::juce_audio_utils
  juce::juce_recommended_config_flags)

# Solo diagnostico: cmake -A Win32 -DARDO_ASAN=ON
option(ARDO_ASAN "Detector de errores de memoria en las pruebas" OFF)
if(ARDO_ASAN)
  target_compile_options(ArdoTests PRIVATE /fsanitize=address /Zi)
  target_link_options(ArdoTests PRIVATE /DEBUG /INCREMENTAL:NO /NODEFAULTLIB:libvcasan.lib /ALTERNATENAME:___you_must_link_with_VCAsan_lib=_main)
endif()
