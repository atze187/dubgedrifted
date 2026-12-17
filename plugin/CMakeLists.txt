# Werksbank als eingebettete Ressource (erzeugt mit tools/make_factory_bank, siehe dort).
juce_add_binary_data(dd_factory_data
    HEADER_NAME "FactoryBankData.h"
    NAMESPACE FactoryBankData
    SOURCES presets/factory/Factory.bank.json)

# Plugin code without Processor/Editor, which the tests can link too.
add_library(dd_plugin_shared STATIC
    PluginInfo.h PluginInfo.cpp
    UiTrace.h UiTrace.cpp
    StateHandoff.h
    HostTransport.h HostTransport.cpp
    PluginState.h PluginState.cpp
    presets/BankFormat.h presets/BankFormat.cpp
    presets/BankStore.h presets/BankStore.cpp
    presets/BankArchive.h presets/BankArchive.cpp
    presets/PresetValues.h presets/PresetValues.cpp
    presets/FactoryBank.h presets/FactoryBank.cpp
    ParameterLayout.h ParameterLayout.cpp
    TargetParams.h TargetParams.cpp)
target_include_directories(dd_plugin_shared PUBLIC ${PROJECT_SOURCE_DIR})
target_compile_definitions(dd_plugin_shared PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0)
target_link_libraries(dd_plugin_shared PUBLIC
    dd_engine
    juce::juce_core
    juce::juce_data_structures
    juce::juce_audio_basics
    juce::juce_audio_processors
    PRIVATE
    dd_factory_data
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# Processor and Editor as sources that each target compiles with its own flags
# (plugin and dd_plugin_tests), so the tests can instantiate both.
add_library(dd_plugin_ui INTERFACE)
target_sources(dd_plugin_ui INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/DubgedriftedProcessor.h
    ${CMAKE_CURRENT_SOURCE_DIR}/DubgedriftedProcessor.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/ui/PanelLook.h
    ${CMAKE_CURRENT_SOURCE_DIR}/ui/PanelLook.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/ui/CpuMeter.h
    ${CMAKE_CURRENT_SOURCE_DIR}/ui/CpuMeter.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/ui/ParamText.h
    ${CMAKE_CURRENT_SOURCE_DIR}/ui/ParamText.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/ui/ParamControls.h
    ${CMAKE_CURRENT_SOURCE_DIR}/ui/ParamControls.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/ui/ModScope.h
    ${CMAKE_CURRENT_SOURCE_DIR}/ui/ModScope.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/ui/OscPanel.h
    ${CMAKE_CURRENT_SOURCE_DIR}/ui/OscPanel.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/ui/FxList.h
    ${CMAKE_CURRENT_SOURCE_DIR}/ui/FxList.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/ui/FxPanel.h
    ${CMAKE_CURRENT_SOURCE_DIR}/ui/FxPanel.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/ui/ModPanel.h
    ${CMAKE_CURRENT_SOURCE_DIR}/ui/ModPanel.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/ui/SlotRow.h
    ${CMAKE_CURRENT_SOURCE_DIR}/ui/SlotRow.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/ui/MatrixPanel.h
    ${CMAKE_CURRENT_SOURCE_DIR}/ui/MatrixPanel.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/ui/CcPanel.h
    ${CMAKE_CURRENT_SOURCE_DIR}/ui/CcPanel.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/ui/CellGrid.h
    ${CMAKE_CURRENT_SOURCE_DIR}/ui/SpectrumView.h
    ${CMAKE_CURRENT_SOURCE_DIR}/ui/SpectrumView.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/ui/Spectrogram.h
    ${CMAKE_CURRENT_SOURCE_DIR}/ui/Spectrogram.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/ui/VectorScope.h
    ${CMAKE_CURRENT_SOURCE_DIR}/ui/VectorScope.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/ui/SourceScope.h
    ${CMAKE_CURRENT_SOURCE_DIR}/ui/SourceScope.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/ui/ModStrip.h
    ${CMAKE_CURRENT_SOURCE_DIR}/ui/ModStrip.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/ui/PerformanceView.h
    ${CMAKE_CURRENT_SOURCE_DIR}/ui/PerformanceView.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/ui/EditView.h
    ${CMAKE_CURRENT_SOURCE_DIR}/ui/EditView.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/ui/PresetBar.h
    ${CMAKE_CURRENT_SOURCE_DIR}/ui/PresetBar.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/ui/Editor.h
    ${CMAKE_CURRENT_SOURCE_DIR}/ui/Editor.cpp)
target_include_directories(dd_plugin_ui INTERFACE ${PROJECT_SOURCE_DIR})
target_link_libraries(dd_plugin_ui INTERFACE
    dd_engine
    dd_plugin_shared
    juce::juce_audio_utils
    juce::juce_audio_processors
    juce::juce_dsp
    juce::juce_gui_basics)

juce_add_plugin(Dubgedrifted
    COMPANY_NAME "atze187"
    BUNDLE_ID "de.atze187.dubgedrifted"
    PLUGIN_MANUFACTURER_CODE Atze
    PLUGIN_CODE Ddrf
    FORMATS VST3
    PRODUCT_NAME "Dubgedrifted"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    VST3_CATEGORIES Instrument Synth)

target_include_directories(Dubgedrifted PRIVATE ${PROJECT_SOURCE_DIR})
target_compile_definitions(Dubgedrifted PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(Dubgedrifted PRIVATE
    dd_engine
    dd_plugin_shared
    dd_plugin_ui
    juce::juce_audio_utils
    juce::juce_audio_processors
    juce::juce_dsp
    juce::juce_gui_basics
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)
