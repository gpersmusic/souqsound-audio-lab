juce_add_plugin(SouqSoundVocalStyles
    COMPANY_NAME "SouqSound"
    BUNDLE_ID "com.souqsound.vocalstyles"
    PLUGIN_MANUFACTURER_CODE Souq
    PLUGIN_CODE SqVs
    PRODUCT_NAME "SouqSound Vocal Styles"
    FORMATS ${SOUQ_FORMATS}
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    VST3_CATEGORIES Fx Pitch Shift Reverb Delay
    AU_MAIN_TYPE kAudioUnitType_Effect
    COPY_PLUGIN_AFTER_BUILD FALSE)

target_sources(SouqSoundVocalStyles PRIVATE
    src/PluginProcessor.cpp
    src/PluginEditor.cpp)
target_include_directories(SouqSoundVocalStyles PRIVATE ../common ${CMAKE_BINARY_DIR}/generated)

target_compile_definitions(SouqSoundVocalStyles PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(SouqSoundVocalStyles
    PRIVATE
        souq_dsp
        juce::juce_audio_utils
        juce::juce_cryptography
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)
