# Plugin code without Processor/Editor (state and presets are added here by later tasks).
add_library(dd_plugin_shared STATIC
    PluginInfo.h PluginInfo.cpp)
target_include_directories(dd_plugin_shared PUBLIC ${PROJECT_SOURCE_DIR})
target_link_libraries(dd_plugin_shared PUBLIC
    dd_engine
    juce::juce_core
    juce::juce_data_structures
    PRIVATE
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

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

target_sources(Dubgedrifted PRIVATE
    DubgedriftedProcessor.h DubgedriftedProcessor.cpp
    ui/Editor.h ui/Editor.cpp)
target_include_directories(Dubgedrifted PRIVATE ${PROJECT_SOURCE_DIR})
target_compile_definitions(Dubgedrifted PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(Dubgedrifted PRIVATE
    dd_engine
    dd_plugin_shared
    juce::juce_audio_utils
    juce::juce_audio_processors
    juce::juce_gui_basics
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)
