# Only the isolated auxiliary executable loads third-party code.
juce_add_console_app(dj_fx_host PRODUCT_NAME "DJ Desktop FX")
target_include_directories(dj_fx_host PRIVATE src)
target_link_libraries(dj_fx_host PRIVATE juce::juce_audio_processors "-framework CoreAudioKit")
target_compile_definitions(dj_fx_host PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0
    JUCE_PLUGINHOST_AU=1 JUCE_PLUGINHOST_VST3=1 JUCE_MODAL_LOOPS_PERMITTED=0)
set(DJ_PLUGIN_CPP src/plugins/HostMain.cpp src/plugins/PluginLoader.cpp src/plugins/PluginRunner.cpp)
set(DJ_PLUGIN_HEADERS src/app/PluginProcess.h src/plugins/SharedExchange.h src/plugins/PluginLoader.h src/plugins/PluginRunner.h)
target_sources(dj_fx_host PRIVATE ${DJ_PLUGIN_CPP})

if(BUILD_TESTING)
    juce_add_plugin(dj_gain_fixture
        COMPANY_NAME "DJ Desktop"
        BUNDLE_ID "local.djdesktop.gainfixture"
        PLUGIN_MANUFACTURER_CODE DjDs PLUGIN_CODE DjGn
        FORMATS VST3 PRODUCT_NAME "DJ Test Gain" VST3_AUTO_MANIFEST FALSE
        COPY_PLUGIN_AFTER_BUILD FALSE)
    target_sources(dj_gain_fixture PRIVATE tests/plugins/GainFixture.cpp)
    target_compile_definitions(dj_gain_fixture PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0)
    target_link_libraries(dj_gain_fixture PRIVATE juce::juce_audio_processors)
    add_executable(dj_plugin_check tests/plugins/ProcessChecks.cpp src/app/PluginProcess.cpp)
    target_include_directories(dj_plugin_check PRIVATE src)
    target_compile_features(dj_plugin_check PRIVATE cxx_std_20)
    add_dependencies(dj_plugin_check dj_gain_fixture_VST3 dj_fx_host)
    add_test(NAME dj_plugin_check COMMAND dj_plugin_check "$<TARGET_FILE:dj_fx_host>"
        "$<TARGET_BUNDLE_DIR:dj_gain_fixture_VST3>")
    list(APPEND DJ_PLUGIN_CPP tests/plugins/GainFixture.cpp tests/plugins/ProcessChecks.cpp)
endif()
set_source_files_properties(${DJ_PLUGIN_CPP} PROPERTIES COMPILE_OPTIONS
    "-std=c++20;-Wall;-Wextra;-Wpedantic;-Wconversion;-Wsign-conversion;-Werror")

add_dependencies(DjDesktop dj_fx_host)
set_property(TARGET DjDesktop APPEND PROPERTY LINK_DEPENDS "$<TARGET_FILE:dj_fx_host>")
add_custom_command(TARGET DjDesktop POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_FILE:dj_fx_host>"
        "$<TARGET_FILE_DIR:DjDesktop>/dj_fx_host"
    VERBATIM)
install(PROGRAMS "$<TARGET_FILE:dj_fx_host>" DESTINATION "DJ Desktop.app/Contents/MacOS")
