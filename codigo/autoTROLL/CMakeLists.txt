cmake_minimum_required(VERSION 3.22)
project(autoTROLL VERSION 0.1.0 LANGUAGES C CXX)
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
juce_add_binary_data(TrollAssets SOURCES ${ASSETS})
set(PLUGIN_SOURCES Source/PluginProcessor.cpp Source/DSP/PitchEngine.cpp Source/State/Params.cpp Source/UI/PluginEditor.cpp)
set(COMMON_DEFS JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)

juce_add_plugin(autoTROLL
  COMPANY_NAME "ARDOPOLIS" BUNDLE_ID com.ardopolis.autotroll
  PLUGIN_MANUFACTURER_CODE Ardo PLUGIN_CODE Atr1
  FORMATS VST3 PRODUCT_NAME "autoTROLL" VST3_CATEGORIES Fx "Pitch Shift"
  IS_SYNTH FALSE NEEDS_MIDI_INPUT FALSE NEEDS_MIDI_OUTPUT FALSE
  COPY_PLUGIN_AFTER_BUILD FALSE)
target_sources(autoTROLL PRIVATE ${PLUGIN_SOURCES})
target_compile_definitions(autoTROLL PUBLIC ${COMMON_DEFS})
target_link_libraries(autoTROLL PRIVATE TrollAssets juce::juce_audio_utils
  PUBLIC juce::juce_recommended_config_flags)

# Pruebas: compila el mismo codigo y ademas carga el .vst3 real como lo haria un DAW.
juce_add_console_app(TrollTests PRODUCT_NAME "TrollTests")
target_sources(TrollTests PRIVATE Tests/Tests.cpp ${PLUGIN_SOURCES})
target_compile_definitions(TrollTests PRIVATE ${COMMON_DEFS} JUCE_PLUGINHOST_VST3=1)
target_link_libraries(TrollTests PRIVATE TrollAssets juce::juce_audio_utils juce::juce_dsp
  juce::juce_recommended_config_flags)
