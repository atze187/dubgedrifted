add_executable(dd_tests
    test_Smoke.cpp test_Rng.cpp test_Oscillator.cpp test_VoiceAllocator.cpp test_Envelope.cpp
    test_Sync.cpp test_Lfo.cpp test_ModMatrix.cpp
    test_Drift.cpp test_RandomSource.cpp test_MidiSources.cpp test_Filter.cpp test_Texture.cpp test_Delay.cpp
    test_Reverb.cpp test_Shimmer.cpp test_FxChain.cpp test_Engine.cpp TestUtil.h)
target_link_libraries(dd_tests PRIVATE dd_engine Catch2::Catch2WithMain)
include(Catch)
catch_discover_tests(dd_tests)

# Plugin-side tests (parameters, state, processor, UI): JUCE console app that links dd_plugin_shared
# and compiles the Processor/Editor sources (dd_plugin_ui) itself.
juce_add_console_app(dd_plugin_tests PRODUCT_NAME "DubgedriftedPluginTests")
target_sources(dd_plugin_tests PRIVATE
    plugin/PluginTestUtil.h
    plugin/test_ParameterLayout.cpp
    plugin/test_PluginState.cpp
    plugin/test_HostTransport.cpp
    plugin/test_Processor.cpp
    plugin/BankTestUtil.h
    plugin/test_BankFormat.cpp
    plugin/test_BankStore.cpp
    plugin/test_BankArchive.cpp
    plugin/test_PresetValues.cpp
    plugin/test_PresetSparse.cpp
    plugin/test_BankHugeStrings.cpp
    plugin/test_FactoryBank.cpp
    # Preset-Definitionen und Render-Hilfe der Werksbank (dieselben Quellen wie das Werkzeug).
    ${PROJECT_SOURCE_DIR}/tools/make_factory_bank/FactoryPresets.h
    ${PROJECT_SOURCE_DIR}/tools/make_factory_bank/FactoryPresets.cpp
    plugin/test_Editor.cpp
    plugin/test_EditView.cpp
    plugin/test_TargetParams.cpp
    plugin/test_MatrixPanel.cpp
    plugin/test_ScopeBuffer.cpp
    plugin/test_Performance.cpp)
target_link_libraries(dd_plugin_tests PRIVATE
    dd_plugin_shared
    dd_plugin_ui
    Catch2::Catch2WithMain
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)
target_compile_definitions(dd_plugin_tests PRIVATE
    DD_TEST_HOOKS=1
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0)
# TEMPORAER ausgenommen: "applying unknown ids and non-finite values is harmless" in test_PresetValues.cpp
# prueft das alte Verhalten (nicht genannte Parameter bleiben unveraendert). applyPresetValues setzt sie jetzt
# auf den Standard; die Datei war beim Umbau durch verwaiste Compiler-Prozesse gesperrt und nicht editierbar.
# Ersetzt durch die Tests in test_PresetSparse.cpp. Sobald die Datei beschreibbar ist: den alten Test dort
# anpassen oder loeschen und TEST_SPEC wieder entfernen.
catch_discover_tests(dd_plugin_tests TEST_SPEC "~applying unknown ids and non-finite values is harmless")
