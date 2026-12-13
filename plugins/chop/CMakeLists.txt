juce_add_plugin(SouqSoundChop
    COMPANY_NAME "SouqSound"
    BUNDLE_ID "com.souqsound.chop"
    PLUGIN_MANUFACTURER_CODE Souq
    PLUGIN_CODE SqCh
    PRODUCT_NAME "SouqSound Chop"
    FORMATS ${SOUQ_FORMATS}
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    VST3_CATEGORIES Instrument Sampler
    AU_MAIN_TYPE kAudioUnitType_MusicDevice
    COPY_PLUGIN_AFTER_BUILD FALSE)

target_sources(SouqSoundChop PRIVATE
    src/PluginProcessor.cpp
    src/PluginEditor.cpp)
target_include_directories(SouqSoundChop PRIVATE ../common ${CMAKE_BINARY_DIR}/generated)

target_compile_definitions(SouqSoundChop PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_USE_MP3AUDIOFORMAT=1)

target_link_libraries(SouqSoundChop
    PRIVATE
        souq_dsp
        juce::juce_audio_utils
        juce::juce_cryptography
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)
