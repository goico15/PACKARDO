cmake_minimum_required(VERSION 3.22)
project(QMEE VERSION 0.1.0 LANGUAGES C CXX)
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
juce_add_binary_data(QmeeAssets SOURCES ${ASSETS})
set(PLUGIN_SOURCES Source/PluginProcessor.cpp Source/DSP/Analyzer.cpp Source/State/Params.cpp Source/UI/PluginEditor.cpp)
set(COMMON_DEFS QMEE_VERSION="${PROJECT_VERSION}" JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)

# Sin signo de pregunta: Windows no lo permite en nombres de archivo. La interfaz si lo muestra.
juce_add_plugin(QMEE
  COMPANY_NAME "ARDOPOLIS" BUNDLE_ID com.ardopolis.qmee
  PLUGIN_MANUFACTURER_CODE Ardo PLUGIN_CODE Qme1
  FORMATS VST3 PRODUCT_NAME "QUE MIERDA ESTOY ESCUCHANDO" VST3_CATEGORIES Fx Analyzer
  IS_SYNTH FALSE NEEDS_MIDI_INPUT FALSE NEEDS_MIDI_OUTPUT FALSE
  COPY_PLUGIN_AFTER_BUILD FALSE)
target_sources(QMEE PRIVATE ${PLUGIN_SOURCES})
target_compile_definitions(QMEE PUBLIC ${COMMON_DEFS})
target_link_libraries(QMEE PRIVATE QmeeAssets juce::juce_audio_utils juce::juce_dsp
  PUBLIC juce::juce_recommended_config_flags)

# Pruebas: compila el mismo codigo y ademas carga el .vst3 real como lo haria un DAW.
juce_add_console_app(QmeeTests PRODUCT_NAME "QmeeTests")
target_sources(QmeeTests PRIVATE Tests/Tests.cpp ${PLUGIN_SOURCES})
target_compile_definitions(QmeeTests PRIVATE ${COMMON_DEFS} JUCE_PLUGINHOST_VST3=1)
target_link_libraries(QmeeTests PRIVATE QmeeAssets juce::juce_audio_utils juce::juce_dsp
  juce::juce_recommended_config_flags)
