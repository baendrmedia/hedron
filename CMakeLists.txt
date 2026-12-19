cmake_minimum_required(VERSION 3.22)

set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "Minimum macOS version")

project(Hedron VERSION 1.2.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(FetchContent)
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG        9.0.6
    GIT_SHALLOW    TRUE
    # patches/: text boxes get Space, Delete and the arrows in REAPER (JUCE's VST3 view never claims keys)
    PATCH_COMMAND  ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_SOURCE_DIR}/patches/apply.cmake
    UPDATE_DISCONNECTED TRUE)
FetchContent_MakeAvailable(JUCE)

if(APPLE)
    set(SL_FORMATS VST3 AU Standalone)
else()
    set(SL_FORMATS VST3 Standalone)
endif()

# Copy into the user plugin folders after a local Mac build. Off in CI and on Windows,
# where the system VST3 folder needs admin rights.
option(SL_COPY_AFTER_BUILD "Copy plugins into the user's plugin folders after building" OFF)

# A build to try out next to the installed Hedron (in REAPER, say): its own name, plugin ID and settings
# ("Hedron Test"), so a project's real Hedron is never replaced by it.
option(HEDRON_TEST_IDENTITY "Build the plugin as \"Hedron Test\" (own name, ID and settings)" OFF)
if(HEDRON_TEST_IDENTITY)
    set(HEDRON_PRODUCT "Hedron Test")
    set(HEDRON_BUNDLE com.hedron.plugintest)
    set(HEDRON_CODE Hdrt)
else()
    set(HEDRON_PRODUCT "Hedron")
    set(HEDRON_BUNDLE com.hedron.plugin)
    set(HEDRON_CODE Hdrn)
endif()

juce_add_plugin(Hedron
    COMPANY_NAME                "Hedron"
    PRODUCT_NAME                "${HEDRON_PRODUCT}"
    BUNDLE_ID                   ${HEDRON_BUNDLE}
    PLUGIN_MANUFACTURER_CODE    Hdrn
    PLUGIN_CODE                 ${HEDRON_CODE}
    FORMATS                     ${SL_FORMATS}
    IS_SYNTH                    FALSE
    NEEDS_MIDI_INPUT            TRUE
    NEEDS_MIDI_OUTPUT           TRUE
    IS_MIDI_EFFECT              FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD     ${SL_COPY_AFTER_BUILD}
    VST3_CATEGORIES             Fx Tools
    AU_MAIN_TYPE                kAudioUnitType_MusicEffect
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT  "Hedron records the band from your audio interface's inputs when you press REC."
    # the app's Mixer tab talks to the X32 / XR18 on the local network (macOS asks the user once)
    PLIST_TO_MERGE              "<plist><dict><key>NSLocalNetworkUsageDescription</key><string>Hedron talks to your X32 or XR18 mixer on the network (the Mixer tab), and sends Art-Net or sACN to the lights if you pick that.</string></dict></plist>"
    ICON_BIG                    Resources/icon.png)

target_sources(Hedron PRIVATE
    Source/Model.cpp
    Source/ModelNames.cpp
    Source/ModelLooks.cpp
    Source/ModelIO.cpp
    Source/ModelPalettes.cpp
    Source/RigLooks.cpp
    Source/RigChanges.cpp
    Source/Engine.cpp
    Source/StandStill.cpp
    Source/MidiDmxEncoder.cpp
    Source/DoremidiSetup.cpp
    Source/OpenDmx.cpp
    Source/NetDmx.cpp
    Source/OutputThread.cpp
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/Visualizer.cpp
    Source/Visualizer3D.cpp
    Source/BandFigures.cpp
    Source/Stage3D.cpp
    Source/Updater.cpp
    Source/OflImport.cpp
    Source/FixtureLibrary.cpp
    Source/Timeline.cpp
    Source/ShowHealth.cpp
    Source/ReaperBridge.cpp
    Source/SongTools.cpp
    Source/DrumHits.cpp
    Source/SongSections.cpp
    Source/AutoLook.cpp
    Source/LookPreview.cpp
    Source/AppSet.cpp
    Source/AppSetIO.cpp
    Source/SetCollect.cpp
    Source/RppImport.cpp
    Source/RppExport.cpp
    Source/AppPlayer.cpp
    Source/AppRecord.cpp
    Source/AppHost.cpp
    Source/AppLogic.cpp
    Source/AppPlaces.cpp
    Source/AppMidiChanges.cpp
    Source/AppLanes.cpp
    Source/AppGigCheck.cpp
    Source/DemoSet.cpp
    Source/LineUp.cpp
    Source/SongLevels.cpp
    Source/AudioOverview.cpp
    Source/AudioSpectrum.cpp
    Source/AppAudio.cpp
    Source/DrumTriggers.cpp
    Source/DrumPlugin.cpp
    Source/LiveDrums.cpp
    Source/AppSession.cpp
    Source/AppSessionPlaces.cpp
    Source/AppSessionFiles.cpp
    Source/AppSessionSongs.cpp
    Source/AppSessionRecord.cpp
    Source/AppSessionVoice.cpp
    Source/VoiceTake.cpp
    Source/AppControl.cpp
    Source/Mixer.cpp
    Source/ChartOcr.cpp
    Source/ChartParse.cpp
)

# the chart reader's text recognition (offline): Apple's Vision on the Mac (ChartOcr.cpp has Windows and Linux)
if(APPLE)
    target_sources(Hedron PRIVATE Source/ChartOcrMac.mm)
    target_link_libraries(Hedron PRIVATE "-framework Vision" "-framework ImageIO")
endif()

# the 3D stage view's drawing: Metal on the Mac, OpenGL on Windows and Linux (on the Mac too, to compare: HEDRON_3D_OPENGL=1)
target_sources(Hedron PRIVATE Source/StageRendererGL.cpp)
if(APPLE)
    target_sources(Hedron PRIVATE Source/StageRendererMac.mm)
    set_source_files_properties(Source/StageRendererMac.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
    target_link_libraries(Hedron PRIVATE "-framework Metal")
endif()

# CI passes the GitHub run number, so every build knows which one it is (for the updater)
set(HEDRON_BUILD 0 CACHE STRING "Build number (CI run number)")

target_compile_definitions(Hedron PUBLIC
    HEDRON_BUILD=${HEDRON_BUILD}
    HEDRON_TEST_IDENTITY=$<BOOL:${HEDRON_TEST_IDENTITY}>
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_PLUGINHOST_VST3=1
    JUCE_STANDALONE_FILTER_WINDOW_USE_KIOSK_MODE=0
    JUCE_USE_MP3AUDIOFORMAT=1
    JUCE_USE_FLAC=1
    JUCE_USE_OGGVORBIS=1)

# The Hedron app: the standalone is our own application (it plays the set itself: audio interface, MIDI devices,
# the Set tab, files) around the plugin's editor, instead of JUCE's stock standalone window.
target_compile_definitions(Hedron_Standalone PRIVATE JUCE_USE_CUSTOM_PLUGIN_STANDALONE_APP=1)
target_sources(Hedron_Standalone PRIVATE Source/AppMain.cpp Source/AppScript.cpp Source/DrumPluginApp.cpp)
# the tube: the new interface, the app's and the plugin's
target_sources(Hedron PRIVATE
    Source/Tube.cpp Source/TubeHost.cpp Source/TubePlain.cpp Source/TubeStageView.cpp Source/TubeStageWindow.cpp Source/TubeView.cpp
    Source/TubePages.cpp Source/TubeSet.cpp Source/TubeSetMore.cpp Source/TubeDrums.cpp Source/TubeShow.cpp Source/TubeShowEdit.cpp
    Source/TubeShowLooks.cpp Source/TubeTimeline.cpp Source/TubeTimelineLights.cpp Source/TubeTimelineShow.cpp Source/TubeTimelineSong.cpp Source/TubeLights.cpp
    Source/TubeMixer.cpp Source/TubeHelp.cpp Source/TubeSettings.cpp Source/TubePatch.cpp Source/TubePatchSheets.cpp Source/TubeLook.cpp
    Source/TubeCalibrate.cpp Source/TubeMidi.cpp Source/TubeStage.cpp Source/TubeLightsStage.cpp Source/TubeCalibrateMore.cpp Source/TubeCalibrateHeads.cpp Source/TubeSheetsSetup.cpp
    Source/TubeSheetsPlace.cpp Source/TubeSheetsGig.cpp Source/TubeSheetsSong.cpp Source/TubeSheetsRecord.cpp)
# the MIDI monitor and Save a report... (when something goes wrong at rehearsal)
target_sources(Hedron PRIVATE Source/TubeSheetsMonitor.cpp Source/AppReport.cpp)
if(APPLE)
    target_sources(Hedron_Standalone PRIVATE Source/DrumPluginMac.mm)
    target_sources(Hedron_Standalone PRIVATE Source/AppScriptMac.mm)   # the scripted click-through (a developer aid)
endif()
# the demo's songs (Try the demo): only the app has them, the plugins don't need 9 MB of audio
juce_add_binary_data(HedronDemo NAMESPACE DemoData HEADER_NAME DemoData.h SOURCES
    "Resources/demo/Whispers in the Void.mp3"
    "Resources/demo/MAGA Quark.mp3")
target_link_libraries(Hedron_Standalone PRIVATE HedronFonts HedronDemo)

# --- Audio drivers for the standalone app
# Linux: ALSA is always on; JACK too (needs libjack-jackd2-dev).
if(UNIX AND NOT APPLE)
    target_compile_definitions(Hedron PUBLIC JUCE_JACK=1)
endif()

# Windows: ASIO. Steinberg's ASIO SDK is not in this repo (see docs/building.md). Point HEDRON_ASIO_SDK_DIR at the
# unzipped "ASIOSDK" folder (the one that contains "common"), or put it in third_party/ASIOSDK, C:/ASIOSDK
# or the folder named by the ASIOSDK_DIR environment variable. Without it the app builds with WASAPI/DirectSound only.
set(HEDRON_ASIO_SDK_DIR "" CACHE PATH "Folder of Steinberg's ASIO SDK (contains common/iasiodrv.h); enables ASIO on Windows")
if(WIN32)
    if(NOT HEDRON_ASIO_SDK_DIR)
        foreach(_cand "${CMAKE_CURRENT_SOURCE_DIR}/third_party/ASIOSDK" "C:/ASIOSDK" "$ENV{ASIOSDK_DIR}")
            if(_cand AND EXISTS "${_cand}/common/iasiodrv.h")
                set(HEDRON_ASIO_SDK_DIR "${_cand}" CACHE PATH "" FORCE)
                break()
            endif()
        endforeach()
    endif()
    if(HEDRON_ASIO_SDK_DIR AND EXISTS "${HEDRON_ASIO_SDK_DIR}/common/iasiodrv.h")
        message(STATUS "Hedron: ASIO enabled (${HEDRON_ASIO_SDK_DIR})")
        target_include_directories(Hedron PUBLIC "${HEDRON_ASIO_SDK_DIR}/common")
        target_compile_definitions(Hedron PUBLIC JUCE_ASIO=1)
    elseif(HEDRON_ASIO_SDK_DIR)
        message(FATAL_ERROR "HEDRON_ASIO_SDK_DIR is set but ${HEDRON_ASIO_SDK_DIR}/common/iasiodrv.h does not exist")
    else()
        message(STATUS "Hedron: ASIO off (no SDK found, set HEDRON_ASIO_SDK_DIR)")
    endif()
endif()

# Mac: sign the app and the AU ad hoc as whole bundles (free, no Apple account). The linker signs only the
# executable, and JUCE's own signing step leaves an already linker-signed bundle alone (it does sign the VST3), so
# their resources (Info.plist, icon) weren't sealed and a downloaded copy was refused as "damaged". Sealed, macOS
# asks once and offers Open Anyway (System Settings > Privacy & Security). Before the copy to ~/Applications below.
if(APPLE)
    foreach(signed IN ITEMS Hedron_Standalone Hedron_AU)
        if(TARGET ${signed})
            add_custom_command(TARGET ${signed} POST_BUILD
                COMMAND codesign --force --sign - --timestamp=none "$<TARGET_BUNDLE_DIR:${signed}>"
                COMMENT "Signing ${signed} ad hoc"
                VERBATIM)
        endif()
    endforeach()
endif()

# Local Mac builds: keep a copy of the standalone app in ~/Applications, so Raycast and Spotlight find it.
# HEDRON_APP_TO_APPLICATIONS does only that (the plugins stay where they are), for the app's own build folder.
option(HEDRON_APP_TO_APPLICATIONS "Copy the standalone Hedron.app to ~/Applications after building (not the plugins)" OFF)
if(APPLE AND (SL_COPY_AFTER_BUILD OR HEDRON_APP_TO_APPLICATIONS))
    add_custom_command(TARGET Hedron_Standalone POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E rm -rf "$ENV{HOME}/Applications/Hedron.app"
        COMMAND ${CMAKE_COMMAND} -E copy_directory "$<TARGET_BUNDLE_DIR:Hedron_Standalone>" "$ENV{HOME}/Applications/Hedron.app"
        COMMENT "Copying Hedron.app to ~/Applications")
endif()

# the CRT look's fonts (SIL Open Font License, see Resources/fonts), the user manual shown on the Help tab and
# Steinberg's ASIO Compatible logo for the About box (unaltered, from the ASIO SDK; its licence asks for it there)
# the band on the 3D stage (tools/band/bake.py; made from Adobe's Mixamo): a checkout without it has plain figures
set(HEDRON_BAND_FILE)
if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/Resources/band.bin)
    set(HEDRON_BAND_FILE Resources/band.bin)
endif()
juce_add_binary_data(HedronFonts SOURCES
    ${HEDRON_BAND_FILE}
    Resources/fonts/VT323-Regular.ttf
    Resources/fonts/ShareTechMono-Regular.ttf
    Resources/fonts/FiraSans-Regular.ttf
    Resources/fonts/FiraSans-Bold.ttf
    "docs/Hedron manual.md"
    Resources/fixture-library.zip
    examples/band-show.hedron
    Resources/asio-compatible.png
    "Resources/demo/Hedron demo.hedronset")

if(HEDRON_BAND_FILE)
    target_compile_definitions(HedronFonts INTERFACE HEDRON_BAND_FIGURES=1)
endif()

target_link_libraries(Hedron
    PRIVATE
        HedronFonts
        juce::juce_audio_utils
        juce::juce_audio_processors
        juce::juce_gui_extra
        juce::juce_opengl
        juce::juce_osc
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# a drum plugin for the click-through scripts (Tests/ui/drumplugin.txt): plays, alternates, crashes and hangs on command
option(HEDRON_TEST_PLUGIN "Build the made-up drum plugin the click-through scripts use" OFF)
if(HEDRON_TEST_PLUGIN)
    juce_add_plugin(TestDrums PRODUCT_NAME "TestDrums" COMPANY_NAME "Hedron" BUNDLE_ID com.hedron.testdrums
        PLUGIN_MANUFACTURER_CODE Hdrn PLUGIN_CODE Tdrm FORMATS VST3 IS_SYNTH TRUE NEEDS_MIDI_INPUT TRUE VST3_AUTO_MANIFEST FALSE)
    target_sources(TestDrums PRIVATE Tests/plugin/TestDrums.cpp)
    target_compile_definitions(TestDrums PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
    target_link_libraries(TestDrums PRIVATE juce::juce_audio_utils PUBLIC juce::juce_recommended_config_flags)
endif()

# --- tests for the engine, encoder and show files (no host needed)
juce_add_console_app(HedronTests PRODUCT_NAME "HedronTests")
target_sources(HedronTests PRIVATE
    Tests/EngineTests.cpp
    Tests/TempoMapTests.cpp
    Tests/SetIoTests.cpp
    Tests/RppImportTests.cpp
    Tests/RppExportTests.cpp
    Tests/PlayerTests.cpp
    Tests/AppHostTests.cpp
    Tests/AppIntegrationTests.cpp
    Tests/LineUpTests.cpp
    Tests/AppShellTests.cpp
    Tests/AppControlTests.cpp
    Tests/StressTests.cpp
    Tests/ChartTests.cpp
    Tests/SetCollectTests.cpp
    Tests/RecordTests.cpp
    Tests/VoiceTests.cpp
    Tests/MixerTests.cpp
    Tests/RigTests.cpp
    Tests/LookPreviewTests.cpp
    Tests/Stage3DTests.cpp
    Tests/SectionTests.cpp
    Tests/TriggerTests.cpp
    Tests/LighterTests.cpp
    Source/DrumTriggers.cpp
    Source/Mixer.cpp
    Source/ChartOcr.cpp
    Source/ChartParse.cpp
    Source/AppLogic.cpp
    Source/AppPlaces.cpp
    Source/AppMidiChanges.cpp
    Source/AppLanes.cpp
    Source/AppGigCheck.cpp
    Source/DemoSet.cpp
    Source/LineUp.cpp
    Source/SongLevels.cpp
    Source/AudioOverview.cpp
    Source/AudioSpectrum.cpp
    Source/AppControl.cpp
    Source/AppSet.cpp
    Source/AppSetIO.cpp
    Source/SetCollect.cpp
    Source/RppImport.cpp
    Source/RppExport.cpp
    Source/AppPlayer.cpp
    Source/AppRecord.cpp
    Source/VoiceTake.cpp
    Source/AppHost.cpp
    Source/ReaperBridge.cpp
    Source/OflImport.cpp
    Source/Timeline.cpp
    Source/ShowHealth.cpp
    Source/DrumHits.cpp
    Source/SongSections.cpp
    Source/AutoLook.cpp
    Source/LookPreview.cpp
    Source/Stage3D.cpp
    Source/BandFigures.cpp
    Source/Model.cpp
    Source/ModelNames.cpp
    Source/ModelLooks.cpp
    Source/ModelIO.cpp
    Source/ModelPalettes.cpp
    Source/RigLooks.cpp
    Source/RigChanges.cpp
    Source/Engine.cpp
    Source/StandStill.cpp
    Source/MidiDmxEncoder.cpp
    Source/NetDmx.cpp
    Source/OpenDmx.cpp
    Source/DoremidiSetup.cpp)
target_compile_definitions(HedronTests PRIVATE JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0
    JUCE_USE_MP3AUDIOFORMAT=1 JUCE_USE_FLAC=1 JUCE_USE_OGGVORBIS=1
    HEDRON_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/Tests/data")
# ReaperBridge.cpp (the app's undo history is tested through it) only needs the VST3 interface headers
if(EXISTS "${juce_SOURCE_DIR}/modules/juce_audio_processors_headless/format_types/VST3_SDK")
    target_include_directories(HedronTests PRIVATE "${juce_SOURCE_DIR}/modules/juce_audio_processors_headless/format_types/VST3_SDK")
else()
    target_include_directories(HedronTests PRIVATE "${juce_SOURCE_DIR}/modules/juce_audio_processors/format_types/VST3_SDK")
endif()
# the 3D view's drawing, for the picture tests (Stage3DTests: OpenGL everywhere, Metal next to it on the Mac)
target_sources(HedronTests PRIVATE Source/StageRendererGL.cpp)
# Save a report...: what goes into the zip, the settings' secrets left out
target_sources(HedronTests PRIVATE Tests/ReportTests.cpp Source/AppReport.cpp)
if(APPLE)
    target_sources(HedronTests PRIVATE Source/ChartOcrMac.mm Source/StageRendererMac.mm)
    target_link_libraries(HedronTests PRIVATE "-framework Vision" "-framework ImageIO" "-framework Metal")
endif()
target_link_libraries(HedronTests PRIVATE HedronFonts HedronDemo juce::juce_audio_basics juce::juce_audio_formats juce::juce_graphics juce::juce_gui_basics juce::juce_opengl juce::juce_osc
    PUBLIC juce::juce_recommended_config_flags)
