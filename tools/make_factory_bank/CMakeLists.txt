# Erzeugt plugin/presets/factory/Factory.bank.json (nur mit -DDD_BUILD_TOOLS=ON). Die Preset-Definitionen
# (FactoryPresets.cpp) benutzen den echten Prozessor; die Tests kompilieren dieselbe Quelle mit.
juce_add_console_app(dd_make_factory_bank PRODUCT_NAME "dd_make_factory_bank")
target_sources(dd_make_factory_bank PRIVATE
    main.cpp
    FactoryPresets.h
    FactoryPresets.cpp)
target_link_libraries(dd_make_factory_bank PRIVATE
    dd_plugin_shared
    dd_plugin_ui
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)
target_compile_definitions(dd_make_factory_bank PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0)
