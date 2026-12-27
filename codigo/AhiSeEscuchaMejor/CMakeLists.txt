cmake_minimum_required(VERSION 3.22)
project(AhiSeEscuchaMejor VERSION 0.1.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>") # no necesita instalar runtimes
file(TO_CMAKE_PATH "$ENV{USERPROFILE}" HOME_DIR)
set(JUCE_DIR "${HOME_DIR}/tools/JUCE" CACHE PATH "Carpeta de JUCE 9.0.7")
if(NOT WIN32 OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
  message(FATAL_ERROR "Solo Windows x64")
endif()
add_compile_options(/utf-8 /MP)
add_subdirectory(${JUCE_DIR} JUCE)

# Nucleo sin JUCE: lo comparten el VST3 y el receptor de OBS.
add_library(asem_core STATIC Core/Pipe.cpp Core/JitterBuffer.cpp Core/SendClient.cpp Core/ReceiveServer.cpp)
target_include_directories(asem_core PUBLIC Core)
target_compile_options(asem_core PRIVATE /W4 /wd4324)
target_link_libraries(asem_core PUBLIC bcrypt advapi32)

juce_add_binary_data(AsemAssets SOURCES Assets/animation_atlas.png Assets/animation_states.json Assets/AsemPixel.ttf)
set(SENDER Sender/PluginProcessor.cpp Sender/PluginEditor.cpp)
set(DEFS JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)

juce_add_plugin(AhiSeEscuchaMejor
  COMPANY_NAME "ARDOPOLIS" BUNDLE_ID com.ardopolis.ahiseescuchamejor
  PLUGIN_MANUFACTURER_CODE Ardo PLUGIN_CODE Asem
  FORMATS VST3 PRODUCT_NAME "AHI SE ESCUCHA MEJOR" PLUGIN_NAME "AHI SE ESCUCHA MEJOR?" VST3_CATEGORIES Fx Tools
  IS_SYNTH FALSE NEEDS_MIDI_INPUT FALSE NEEDS_MIDI_OUTPUT FALSE COPY_PLUGIN_AFTER_BUILD FALSE)
target_sources(AhiSeEscuchaMejor PRIVATE ${SENDER})
target_compile_definitions(AhiSeEscuchaMejor PUBLIC ${DEFS})
target_link_libraries(AhiSeEscuchaMejor PRIVATE asem_core AsemAssets juce::juce_audio_utils PUBLIC juce::juce_recommended_config_flags)

add_executable(AsemTestReceiver Receiver/TestReceiver.cpp)
target_link_libraries(AsemTestReceiver PRIVATE asem_core)

juce_add_console_app(AsemTests PRODUCT_NAME "AsemTests")
target_sources(AsemTests PRIVATE Tests/Tests.cpp ${SENDER})
target_compile_definitions(AsemTests PRIVATE ${DEFS} JUCE_PLUGINHOST_VST3=1)
target_link_libraries(AsemTests PRIVATE asem_core AsemAssets juce::juce_audio_utils juce::juce_recommended_config_flags)

# Fuente de OBS. Usa los encabezados del tag exacto de la version instalada y el obs.lib de Tools/make_obs_lib.ps1.
set(OBS_SRC "${HOME_DIR}/tools/obs-studio-33.0.3" CACHE PATH "Codigo de OBS del mismo tag que la version instalada")
set(OBS_LIB "${HOME_DIR}/tools/build/obs-33.0.3-lib/obs.lib" CACHE FILEPATH "Biblioteca de importacion de libobs")
if(EXISTS "${OBS_LIB}" AND EXISTS "${OBS_SRC}/libobs/obs-module.h")
  add_library(obs_sdk INTERFACE)
  target_include_directories(obs_sdk INTERFACE Receiver/obs/include "${OBS_SRC}/libobs")
  target_link_libraries(obs_sdk INTERFACE "${OBS_LIB}")
  add_library(ahi-se-escucha-mejor MODULE Receiver/obs/plugin.cpp)
  target_link_libraries(ahi-se-escucha-mejor PRIVATE asem_core obs_sdk)
  add_executable(AsemObsTests Tests/ObsTests.cpp)
  target_link_libraries(AsemObsTests PRIVATE asem_core obs_sdk)
else()
  message(WARNING "Sin SDK de OBS: no se compila el receptor")
endif()
