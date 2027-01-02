cmake_minimum_required(VERSION 3.21)
project(FlintIgniteSDK VERSION 1.0 LANGUAGES C CXX)

include(cmake/FlintGenerate.cmake)
flint_generate_sdk(OUTPUT_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated" EXAMPLES)

add_library(flint_platform STATIC
    src/manifest.cpp
    src/storage.cpp
    src/flim.cpp
    src/icons.cpp
    src/resources.cpp
    src/lua_app.cpp
    src/runtime.cpp
    src/sensors.cpp
    src/service_runtime.cpp
    src/core_background.cpp
    src/core_hardware.cpp
    src/core_alarms.cpp
    src/core_timer.cpp
    src/core_sensors.cpp
    src/core.cpp
    src/core_ui.cpp
    src/core_touch.cpp
    src/fonts.cpp
)
add_library(Flint::Platform ALIAS flint_platform)
set_target_properties(flint_platform PROPERTIES EXPORT_NAME Platform)
target_include_directories(flint_platform PUBLIC
    $<BUILD_INTERFACE:${FLINT_GENERATED_INCLUDE_DIR}>
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>)
target_compile_features(flint_platform PUBLIC cxx_std_20)
if(MSVC)
    target_compile_options(flint_platform PUBLIC /utf-8)
    target_compile_definitions(flint_platform PUBLIC _CRT_SECURE_NO_WARNINGS)
else()
    target_compile_options(flint_platform PRIVATE -Wall -Wextra)
endif()

option(FLINT_ENABLE_LUA "Enable bounded experimental Lua execution on host" ON)
if(FLINT_ENABLE_LUA)
    include(cmake/LuaSources.cmake)
    target_sources(flint_platform PRIVATE ${FLINT_LUA_CORE})
    target_include_directories(flint_platform PRIVATE third_party/lua)
    target_compile_definitions(flint_platform PUBLIC ${FLINT_LUA_DEFINITIONS})
endif()

option(FLINT_SDK_TOOLS "Build host-side Ignite SDK validator" ON)
if(FLINT_SDK_TOOLS)
    # The doctor command can check build inputs even after the SDK is relocated.
    function(ignite_input_digest output)
        set(_hashes "")
        foreach(_input IN LISTS ARGN)
            file(SHA256 "${_input}" _hash)
            string(APPEND _hashes "${_hash}")
        endforeach()
        string(SHA256 _digest "${_hashes}")
        set(${output} "${_digest}" PARENT_SCOPE)
    endfunction()
    ignite_input_digest(_registry_digest "${CMAKE_CURRENT_SOURCE_DIR}/spec/permissions.json"
        "${CMAKE_CURRENT_SOURCE_DIR}/spec/sensors.json" "${CMAKE_CURRENT_SOURCE_DIR}/spec/services.json")
    add_executable(ignite-run tools/sdk_run.cpp)
    target_link_libraries(ignite-run PRIVATE flint_platform)
    # Use the same generated, validated providers as the device. Do not expose
    # unrelated factory apps or services in an ordinary preview.
    set(_ignite_preview_packages "${FLINT_FACTORY_DIR}/locale.ignit"
        "${FLINT_FACTORY_DIR}/locale-ru.ignit" "${FLINT_FACTORY_DIR}/theme.ignit")
    ignite_input_digest(_preview_digest ${_ignite_preview_packages})
    target_compile_definitions(ignite-run PRIVATE FLINT_PREVIEW_DIGEST="${_preview_digest}")
    add_custom_target(ignite-preview-providers
        COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:ignite-run>/ignite-preview"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${_ignite_preview_packages}
            "$<TARGET_FILE_DIR:ignite-run>/ignite-preview"
        DEPENDS ${_ignite_preview_packages}
        VERBATIM)
    add_dependencies(ignite-run ignite-preview-providers)
    add_executable(ignite-check tools/sdk_check.cpp)
    target_link_libraries(ignite-check PRIVATE flint_platform)
    foreach(_tool IN ITEMS ignite-check ignite-run)
        target_compile_definitions(${_tool} PRIVATE FLINT_REGISTRY_DIGEST="${_registry_digest}")
    endforeach()
endif()

option(FLINT_PLATFORM_TESTS "Build local platform tests" ON)
if(FLINT_PLATFORM_TESTS)
    enable_testing()
    find_package(Python3 COMPONENTS Interpreter REQUIRED)
    add_test(NAME documentation COMMAND ${Python3_EXECUTABLE} -B
        ${CMAKE_CURRENT_SOURCE_DIR}/tools/check_docs.py)
    add_test(NAME documentation_checker COMMAND ${Python3_EXECUTABLE} -B
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_docs.py)
    add_test(NAME companion_client COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_companion.py)
    add_test(NAME registry_validation COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_registry.py)
    add_executable(spark_interaction_tests tests/spark_interaction.cpp)
    target_link_libraries(spark_interaction_tests PRIVATE flint_platform)
    add_test(NAME spark_interaction COMMAND ${Python3_EXECUTABLE} -B
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_spark_interaction.py
        $<TARGET_FILE:spark_interaction_tests> ${CMAKE_CURRENT_BINARY_DIR}/spark-previews
        $<BOOL:${FLINT_ENABLE_LUA}>)
    add_executable(settings_persistence_tests tests/settings_persistence.cpp)
    target_link_libraries(settings_persistence_tests PRIVATE flint_platform)
    set(_settings_cases count bytes interrupted)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        target_compile_definitions(settings_persistence_tests PRIVATE FLINT_WRAP_RENAME)
        target_link_options(settings_persistence_tests PRIVATE "LINKER:--wrap=rename")
        list(APPEND _settings_cases publish)
    endif()
    foreach(_case IN LISTS _settings_cases)
        add_test(NAME settings_persistence_${_case} COMMAND settings_persistence_tests
            "${FLINT_FACTORY_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/temp" ${_case})
    endforeach()
    add_executable(sync_history_tests tests/sync_history.cpp)
    target_link_libraries(sync_history_tests PRIVATE flint_platform)
    add_test(NAME sync_history COMMAND sync_history_tests "${FLINT_FACTORY_DIR}"
        "${CMAKE_CURRENT_SOURCE_DIR}/temp")
    add_executable(clock_chooser_tests tests/clock_chooser.cpp)
    target_link_libraries(clock_chooser_tests PRIVATE flint_platform)
    add_test(NAME clock_chooser COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_clock_chooser.py $<TARGET_FILE:clock_chooser_tests>
        ${CMAKE_CURRENT_BINARY_DIR}/chooser-previews $<BOOL:${FLINT_ENABLE_LUA}>)
    add_executable(quick_settings_tests tests/quick_settings.cpp)
    target_link_libraries(quick_settings_tests PRIVATE flint_platform)
    add_test(NAME quick_settings COMMAND ${Python3_EXECUTABLE} -B
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_quick_settings.py $<TARGET_FILE:quick_settings_tests>
        ${CMAKE_CURRENT_BINARY_DIR}/quick-previews $<BOOL:${FLINT_ENABLE_LUA}>)
    add_executable(watch_only_tests tests/watch_only.cpp)
    target_link_libraries(watch_only_tests PRIVATE flint_platform)
    add_test(NAME watch_only COMMAND ${Python3_EXECUTABLE} -B
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_watch_only.py $<TARGET_FILE:watch_only_tests>
        $<BOOL:${FLINT_ENABLE_LUA}>)
    foreach(_role IN ITEMS launcher settings)
        add_test(NAME foreground_role_${_role} COMMAND ${Python3_EXECUTABLE} -B
            ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_watch_only.py $<TARGET_FILE:watch_only_tests>
            $<BOOL:${FLINT_ENABLE_LUA}> --foreground-role ${_role})
    endforeach()
    add_test(NAME safe_mode COMMAND ${Python3_EXECUTABLE} -B
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_watch_only.py $<TARGET_FILE:watch_only_tests>
        $<BOOL:${FLINT_ENABLE_LUA}> --safe-mode)
    add_executable(flim_tests tests/flim.cpp)
    target_link_libraries(flim_tests PRIVATE flint_platform)
    add_test(NAME flim_decoder COMMAND flim_tests)
    add_executable(icon_tests tests/icons.cpp)
    target_link_libraries(icon_tests PRIVATE flint_platform)
    add_test(NAME app_icons COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_icons.py $<TARGET_FILE:icon_tests>)
    add_executable(resource_tests tests/resources.cpp)
    target_link_libraries(resource_tests PRIVATE flint_platform)
    add_test(NAME resource_rendering COMMAND resource_tests)
    if(FLINT_ENABLE_LUA)
        add_executable(system_calendar_tests tests/system_calendar.cpp)
        target_link_libraries(system_calendar_tests PRIVATE flint_platform)
        add_test(NAME system_calendar COMMAND ${Python3_EXECUTABLE} -B
            ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_clock_ui.py $<TARGET_FILE:system_calendar_tests>
            "${FLINT_FACTORY_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/system-calendar-previews" calendar marked agenda edit keys)
        set_tests_properties(system_calendar PROPERTIES TIMEOUT 45)
        add_executable(system_timer_tests tests/system_timer.cpp)
        target_link_libraries(system_timer_tests PRIVATE flint_platform)
        add_test(NAME system_timer COMMAND ${Python3_EXECUTABLE} -B
            ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_clock_ui.py $<TARGET_FILE:system_timer_tests>
            "${FLINT_FACTORY_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/system-timer-previews" timer ready running ring)
        set_tests_properties(system_timer PROPERTIES TIMEOUT 45)
        add_executable(alarm_tests tests/alarms.cpp)
        target_link_libraries(alarm_tests PRIVATE flint_platform)
        add_test(NAME alarms COMMAND ${Python3_EXECUTABLE} -B
            ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_clock_ui.py $<TARGET_FILE:alarm_tests>
            "${FLINT_FACTORY_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/alarm-previews" alarms edit ring)
        set_tests_properties(alarms PROPERTIES TIMEOUT 45)
        add_executable(core_tests tests/core.cpp)
        target_link_libraries(core_tests PRIVATE flint_platform)
        add_executable(system_ui_tests tests/system_ui.cpp)
        target_link_libraries(system_ui_tests PRIVATE flint_platform)
        add_executable(presentation_tests tests/presentation.cpp)
        target_link_libraries(presentation_tests PRIVATE flint_platform)
        add_executable(touch_tests tests/touch.cpp)
        target_link_libraries(touch_tests PRIVATE flint_platform)
        add_executable(services_ui_tests tests/services_ui.cpp)
        target_link_libraries(services_ui_tests PRIVATE flint_platform)
        add_test(NAME services_ui COMMAND services_ui_tests
            "${FLINT_FACTORY_DIR}/services.ignit" "${CMAKE_CURRENT_BINARY_DIR}/services-previews")
        add_test(NAME touch_navigation COMMAND ${Python3_EXECUTABLE}
            ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_touch.py $<TARGET_FILE:touch_tests>
            ${CMAKE_CURRENT_BINARY_DIR}/touch-previews)
        add_test(NAME system_ui COMMAND ${Python3_EXECUTABLE}
            ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_system_ui.py $<TARGET_FILE:system_ui_tests>
            ${CMAKE_CURRENT_BINARY_DIR}/system-ui-previews $<TARGET_FILE:presentation_tests>)
        add_test(NAME core_integration
            COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_core.py $<TARGET_FILE:core_tests>
        )
    endif()
    add_executable(platform_tests tests/contracts.cpp)
    add_executable(text_layout_tests tests/text_layout.cpp)
    target_link_libraries(text_layout_tests PRIVATE flint_platform)
    add_test(NAME text_layout COMMAND text_layout_tests)
    target_link_libraries(platform_tests PRIVATE flint_platform)
    add_test(NAME contracts COMMAND platform_tests)
    add_test(NAME package_interop
        COMMAND ${Python3_EXECUTABLE}
            ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_builder.py $<TARGET_FILE:platform_tests>
    )
endif()

if(FLINT_PLATFORM_TESTS AND FLINT_SDK_TOOLS)
    set(_flint_sdk_lua_arg)
    set(_flint_profile_filter)
    if(NOT FLINT_ENABLE_LUA)
        set(_flint_sdk_lua_arg --without-lua)
        set(_flint_profile_filter -k declarative)
    endif()
    add_test(NAME sdk_storage COMMAND ${Python3_EXECUTABLE} -B
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_storage.py $<TARGET_FILE:ignite-check>)
    add_test(NAME sdk_inspect COMMAND ${Python3_EXECUTABLE} -B
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_inspect.py $<TARGET_FILE:ignite-check>
        ${FLINT_EXAMPLES_DIR} ${_flint_sdk_lua_arg})
    add_executable(watchface_tests tests/watchfaces.cpp)
    target_link_libraries(watchface_tests PRIVATE flint_platform)
    add_test(NAME watchfaces COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_watchfaces.py
        $<TARGET_FILE:ignite-check> $<TARGET_FILE:watchface_tests>
        ${CMAKE_CURRENT_BINARY_DIR}/watchface-previews ${_flint_sdk_lua_arg})

    add_test(NAME sdk_ui_profile COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_ui_profile.py $<TARGET_FILE:ignite-run> ${_flint_profile_filter})
    set_tests_properties(sdk_ui_profile PROPERTIES TIMEOUT 120)
    add_test(NAME sdk_workflow COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_sdk.py $<TARGET_FILE:ignite-check> ${_flint_sdk_lua_arg})
endif()

# Standalone SDK installation and dependency exports.
include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
install(TARGETS flint_platform EXPORT FlintPlatformTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
    PATTERN "registry.h" EXCLUDE PATTERN "services.h" EXCLUDE PATTERN "sensor_registry.h" EXCLUDE)
install(FILES "${FLINT_GENERATED_INCLUDE_DIR}/flint/registry.h"
    "${FLINT_GENERATED_INCLUDE_DIR}/flint/services.h"
    "${FLINT_GENERATED_INCLUDE_DIR}/flint/sensor_registry.h"
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/flint)
install(EXPORT FlintPlatformTargets NAMESPACE Flint::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/FlintPlatform)
configure_package_config_file(cmake/FlintPlatformConfig.cmake.in
    ${CMAKE_CURRENT_BINARY_DIR}/FlintPlatformConfig.cmake
    INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/FlintPlatform)
write_basic_package_version_file(${CMAKE_CURRENT_BINARY_DIR}/FlintPlatformConfigVersion.cmake
    VERSION ${PROJECT_VERSION} COMPATIBILITY ExactVersion)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/FlintPlatformConfig.cmake
    ${CMAKE_CURRENT_BINARY_DIR}/FlintPlatformConfigVersion.cmake
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/FlintPlatform)
if(FLINT_SDK_TOOLS)
    install(TARGETS ignite-check ignite-run RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
    install(FILES ${_ignite_preview_packages} DESTINATION ${CMAKE_INSTALL_BINDIR}/ignite-preview)
    install(PROGRAMS tools/ignite.py DESTINATION ${CMAKE_INSTALL_BINDIR} RENAME ignite)
    install(FILES tools/ignite_doctor.py tools/ignite_inspect.py tools/ignite_storage.py tools/ui_profile.py
        tools/compile_ignite.py tools/build_package.py tools/flim.py
        DESTINATION ${CMAKE_INSTALL_BINDIR})
endif()

if(FLINT_PLATFORM_TESTS AND FLINT_SDK_TOOLS)
    add_test(NAME doctor COMMAND ${Python3_EXECUTABLE} -B
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_doctor.py $<TARGET_FILE_DIR:ignite-check>)
    add_test(NAME sdk_install COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_sdk_install.py
        ${CMAKE_CURRENT_BINARY_DIR} ${CMAKE_COMMAND} "$<CONFIG>")
endif()

if(FLINT_PLATFORM_TESTS AND FLINT_ENABLE_LUA)
    add_executable(async_install_tests tests/async_install.cpp)
    target_link_libraries(async_install_tests PRIVATE flint_platform)
    add_test(NAME async_install COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_async_install.py $<TARGET_FILE:async_install_tests>)
    set_tests_properties(async_install PROPERTIES TIMEOUT 40)
    add_executable(install_recovery_tests tests/install_recovery.cpp)
    target_link_libraries(install_recovery_tests PRIVATE flint_platform)
    add_test(NAME install_recovery COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_install_recovery.py $<TARGET_FILE:install_recovery_tests>)
    set_tests_properties(install_recovery PROPERTIES TIMEOUT 40)
    add_executable(lua_tests tests/lua.cpp)
    target_link_libraries(lua_tests PRIVATE flint_platform)
    add_test(NAME lua_sandbox COMMAND lua_tests)
    set_tests_properties(lua_sandbox PROPERTIES TIMEOUT 10)
endif()

if(FLINT_PLATFORM_TESTS AND FLINT_SDK_TOOLS AND FLINT_ENABLE_LUA)
    add_test(NAME example_upgrades COMMAND ${Python3_EXECUTABLE} -B
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_example_upgrades.py $<TARGET_FILE:ignite-check>)
    add_executable(scenario_clock_tests tests/scenario_clock.cpp)
    target_link_libraries(scenario_clock_tests PRIVATE flint_platform)
    add_test(NAME scenario_clock COMMAND scenario_clock_tests)
    set_tests_properties(scenario_clock PROPERTIES TIMEOUT 10)
    add_test(NAME documentation_examples COMMAND ${Python3_EXECUTABLE} -B
        ${CMAKE_CURRENT_SOURCE_DIR}/tools/check_docs.py --examples
        --validator $<TARGET_FILE:ignite-check> --runner $<TARGET_FILE:ignite-run>)
    set_tests_properties(documentation_examples PROPERTIES TIMEOUT 60 ENVIRONMENT
        "PYTHONDONTWRITEBYTECODE=1;TMPDIR=${CMAKE_CURRENT_SOURCE_DIR}/temp;TEMP=${CMAKE_CURRENT_SOURCE_DIR}/temp;TMP=${CMAKE_CURRENT_SOURCE_DIR}/temp")
    add_executable(calendar_timer_budget_tests tests/calendar_timer_budget.cpp)
    target_link_libraries(calendar_timer_budget_tests PRIVATE flint_platform)
    add_test(NAME calendar_timer_budget COMMAND calendar_timer_budget_tests
        "${FLINT_EXAMPLES_DIR}/calendar/sample.ignit" "${FLINT_EXAMPLES_DIR}/timer/sample.ignit"
        "${FLINT_FACTORY_DIR}/calendar.ignit" "${FLINT_FACTORY_DIR}/timer.ignit")
    foreach(_app IN ITEMS calendar calculator)
        add_executable(${_app}_tests tests/${_app}.cpp)
        target_link_libraries(${_app}_tests PRIVATE flint_platform)
        add_test(NAME ${_app} COMMAND ${Python3_EXECUTABLE} -B
            ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_${_app}.py
            $<TARGET_FILE:${_app}_tests> $<TARGET_FILE:ignite-check>
            ${CMAKE_CURRENT_BINARY_DIR}/${_app}-previews)
    endforeach()
    set_tests_properties(calendar PROPERTIES TIMEOUT 90)
    set_tests_properties(calculator PROPERTIES TIMEOUT 30)
    add_test(NAME lua_packages COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_lua_packages.py
        $<TARGET_FILE:ignite-check> $<TARGET_FILE:ignite-run>)
    set_tests_properties(lua_packages PROPERTIES TIMEOUT 20)
endif()

if(FLINT_PLATFORM_TESTS AND FLINT_ENABLE_LUA)
    add_executable(lua_core_tests tests/lua_core.cpp)
    target_link_libraries(lua_core_tests PRIVATE flint_platform)
    add_test(NAME lua_core COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_lua_core.py $<TARGET_FILE:lua_core_tests>)
    set_tests_properties(lua_core PROPERTIES TIMEOUT 10)
endif()

# Keep the mixed-license scope, legal originals and operative permissions together.
install(FILES LICENSE NOTICE README.md DESTINATION ${CMAKE_INSTALL_DATADIR}/FlintIgniteSDK)
install(FILES docs/watchfaces.png docs/spark-ui.png DESTINATION ${CMAKE_INSTALL_DATADIR}/FlintIgniteSDK/docs)
install(DIRECTORY LICENSES/ DESTINATION ${CMAKE_INSTALL_DATADIR}/FlintIgniteSDK/LICENSES)
install(DIRECTORY docs/ru docs/en
    DESTINATION ${CMAKE_INSTALL_DATADIR}/FlintIgniteSDK/docs
    FILES_MATCHING PATTERN "*.md" PATTERN "*.png")
# Keep real device packages separate from the simulator's three preview providers.
install(DIRECTORY system/ DESTINATION ${CMAKE_INSTALL_DATADIR}/FlintIgniteSDK/system
    FILES_MATCHING PATTERN "*.json" PATTERN "*.lua" PATTERN "*.png")
install(FILES tests/spark_screen.h DESTINATION ${CMAKE_INSTALL_DATADIR}/FlintIgniteSDK/tests)
file(GLOB _factory_sources "${CMAKE_CURRENT_SOURCE_DIR}/system/*.json")
foreach(_source IN LISTS _factory_sources)
    if(NOT FLINT_ENABLE_LUA)
        # A single unsupported Lua component makes the entire package inadmissible.
        file(READ "${_source}" _project)
        string(JSON _count LENGTH "${_project}" components)
        math(EXPR _last "${_count} - 1")
        foreach(_index RANGE ${_last})
            string(JSON _logic ERROR_VARIABLE _missing TYPE "${_project}" components ${_index} logic)
            if(NOT _missing)
                break()
            endif()
        endforeach()
        if(NOT _missing)
            continue()
        endif()
    endif()
    get_filename_component(_name "${_source}" NAME_WLE)
    install(FILES "${FLINT_FACTORY_DIR}/${_name}.ignit"
        DESTINATION ${CMAKE_INSTALL_DATADIR}/FlintIgniteSDK/factory)
endforeach()

install(DIRECTORY examples/counter examples/icons examples/pc-monitor examples/sensors
    examples/text-layout examples/thermometer-service
    DESTINATION ${CMAKE_INSTALL_DATADIR}/FlintIgniteSDK/examples
    FILES_MATCHING PATTERN "project.json" PATTERN "scenario.json" PATTERN "*.lua" PATTERN "*.png")

# Keep all Spark projects and guide assets together in a relocated SDK.
# Ship prebuilt packages only when this SDK can run them.
set(_spark_faces face-dashboard face-dusk face-ember face-essential
    face-midnight face-mono face-pulse face-terminal)
set(_spark_scripted_faces face-classic face-orbit)
set(_spark_apps calculator calendar stopwatch timer world-clock device-info multi-screen notes)
set(_spark_examples "${CMAKE_INSTALL_DATADIR}/FlintIgniteSDK/examples")
foreach(_example IN LISTS _spark_faces _spark_scripted_faces _spark_apps ITEMS hello-world)
    install(DIRECTORY "examples/${_example}" DESTINATION "${_spark_examples}"
        FILES_MATCHING PATTERN "project.json" PATTERN "scenario.json" PATTERN "*.lua"
        PATTERN "*.png" PATTERN "Lato-Calculator.ttf" PATTERN "Lato-Calendar.ttf"
        PATTERN "Lato-LICENSE.txt")
    if(FLINT_ENABLE_LUA OR _example IN_LIST _spark_faces OR _example STREQUAL "hello-world")
        install(FILES "${FLINT_EXAMPLES_DIR}/${_example}/sample.ignit"
            DESTINATION "${_spark_examples}/${_example}")
    endif()
endforeach()
install(FILES third_party/lua/lua.h third_party/lua/README.flint
    DESTINATION ${CMAKE_INSTALL_DATADIR}/FlintIgniteSDK/third_party/lua)
install(FILES include/flint/graphics/fonts/Lato-LICENSE.txt
    DESTINATION ${CMAKE_INSTALL_DATADIR}/FlintIgniteSDK/third_party/Lato)

install(DIRECTORY .github/assets/
    DESTINATION ${CMAKE_INSTALL_DATADIR}/FlintIgniteSDK/.github/assets
    FILES_MATCHING PATTERN "readme-hero*.svg" PATTERN "quick-*.png")

if(FLINT_PLATFORM_TESTS AND FLINT_ENABLE_LUA)
    add_executable(app_api_tests tests/app_api.cpp)
    target_link_libraries(app_api_tests PRIVATE flint_platform)
    add_test(NAME app_api COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_app_api.py $<TARGET_FILE:app_api_tests>)
    set_tests_properties(app_api PROPERTIES TIMEOUT 20)
endif()
if(FLINT_PLATFORM_TESTS AND FLINT_SDK_TOOLS AND FLINT_ENABLE_LUA)
    add_executable(timer_tests tests/timer.cpp)
    target_link_libraries(timer_tests PRIVATE flint_platform)
    add_test(NAME timer COMMAND ${Python3_EXECUTABLE} -B
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_timer.py
        $<TARGET_FILE:ignite-check> $<TARGET_FILE:ignite-run> $<TARGET_FILE:timer_tests>
        ${CMAKE_CURRENT_BINARY_DIR}/timer-previews)
    set_tests_properties(timer PROPERTIES TIMEOUT 60)
    add_test(NAME sdk_scenarios COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_scenarios.py
        $<TARGET_FILE:ignite-run> $<TARGET_FILE:ignite-check>)
    set_tests_properties(sdk_scenarios PROPERTIES TIMEOUT 30)
    add_executable(notes_tests tests/notes.cpp)
    target_link_libraries(notes_tests PRIVATE flint_platform)
    add_test(NAME notes COMMAND ${Python3_EXECUTABLE} -B
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_notes.py $<TARGET_FILE:notes_tests>
        "${FLINT_FACTORY_DIR}" "${FLINT_EXAMPLES_DIR}/notes/sample.ignit"
        "${CMAKE_CURRENT_BINARY_DIR}/notes-previews" $<TARGET_FILE:ignite-run>)
    add_executable(world_clock_tests tests/world_clock.cpp)
    target_link_libraries(world_clock_tests PRIVATE flint_platform)
    add_test(NAME world_clock COMMAND ${Python3_EXECUTABLE} -B
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_world_clock.py $<TARGET_FILE:world_clock_tests>
        "${FLINT_FACTORY_DIR}" "${FLINT_EXAMPLES_DIR}/world-clock/sample.ignit"
        "${CMAKE_CURRENT_BINARY_DIR}/world-clock-previews")
    add_executable(multi_screen_tests tests/multi_screen.cpp)
    target_link_libraries(multi_screen_tests PRIVATE flint_platform)
    add_test(NAME multi_screen COMMAND ${Python3_EXECUTABLE} -B
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_multi_screen.py $<TARGET_FILE:multi_screen_tests>
        "${FLINT_FACTORY_DIR}" "${FLINT_EXAMPLES_DIR}/multi-screen/sample.ignit"
        "${CMAKE_CURRENT_BINARY_DIR}/multi-screen-previews" $<TARGET_FILE:ignite-run>)
    add_executable(device_info_tests tests/device_info.cpp)
    target_link_libraries(device_info_tests PRIVATE flint_platform)
    add_test(NAME device_info COMMAND ${Python3_EXECUTABLE} -B
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_device_info.py $<TARGET_FILE:device_info_tests>
        "${FLINT_FACTORY_DIR}" "${FLINT_EXAMPLES_DIR}/device-info/sample.ignit"
        "${CMAKE_CURRENT_BINARY_DIR}/device-info-previews" $<TARGET_FILE:ignite-run>)
    add_executable(stopwatch_tests tests/stopwatch.cpp)
    target_link_libraries(stopwatch_tests PRIVATE flint_platform)
    add_test(NAME stopwatch COMMAND ${Python3_EXECUTABLE} -B
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_stopwatch.py
        $<TARGET_FILE:ignite-run> $<TARGET_FILE:ignite-check> $<TARGET_FILE:stopwatch_tests>
        "${FLINT_FACTORY_DIR}" "${FLINT_EXAMPLES_DIR}/stopwatch/sample.ignit"
        "${CMAKE_CURRENT_BINARY_DIR}/stopwatch-previews")
    set_tests_properties(stopwatch PROPERTIES TIMEOUT 30)
endif()

if(FLINT_PLATFORM_TESTS AND FLINT_ENABLE_LUA)
    add_executable(manual_clock_tests tests/manual_clock.cpp)
    target_link_libraries(manual_clock_tests PRIVATE flint_platform)
    add_test(NAME manual_clock COMMAND ${Python3_EXECUTABLE} -B
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_manual_clock.py $<TARGET_FILE:manual_clock_tests>
        "${FLINT_FACTORY_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/manual-clock-previews")
    add_executable(launcher_remove_tests tests/launcher_remove.cpp)
    target_link_libraries(launcher_remove_tests PRIVATE flint_platform)
    add_test(NAME launcher_remove COMMAND ${Python3_EXECUTABLE} -B
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_launcher_remove.py $<TARGET_FILE:launcher_remove_tests>
        "${FLINT_FACTORY_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/launcher-remove-previews")
    add_executable(launcher_icon_tests tests/launcher_icons.cpp)
    target_link_libraries(launcher_icon_tests PRIVATE flint_platform)
    foreach(_scenario IN ITEMS icons details)
        add_test(NAME launcher_${_scenario} COMMAND ${Python3_EXECUTABLE} -B
            ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_launcher_icons.py $<TARGET_FILE:launcher_icon_tests>
            ${_scenario} "${CMAKE_CURRENT_BINARY_DIR}/launcher-${_scenario}.ppm")
        set_tests_properties(launcher_${_scenario} PROPERTIES TIMEOUT 40)
    endforeach()
endif()

if(FLINT_PLATFORM_TESTS)
    add_test(NAME factory_comparison COMMAND ${Python3_EXECUTABLE} -B
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_compare_factory.py)
    add_test(NAME generation_isolation COMMAND ${Python3_EXECUTABLE} -B
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_generation.py)
    file(MAKE_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/temp")
    get_property(_flint_tests DIRECTORY PROPERTY TESTS)
    set_tests_properties(${_flint_tests} PROPERTIES ENVIRONMENT
        "FLINT_FACTORY_DIR=${FLINT_FACTORY_DIR};FLINT_EXAMPLES_DIR=${FLINT_EXAMPLES_DIR};PYTHONDONTWRITEBYTECODE=1;TMPDIR=${CMAKE_CURRENT_SOURCE_DIR}/temp;TEMP=${CMAKE_CURRENT_SOURCE_DIR}/temp;TMP=${CMAKE_CURRENT_SOURCE_DIR}/temp")
endif()

if(FLINT_PLATFORM_TESTS)
    add_executable(sensor_tests tests/sensors.cpp)
    target_link_libraries(sensor_tests PRIVATE flint_platform)
    add_test(NAME sensor_broker COMMAND sensor_tests)
endif()
if(FLINT_PLATFORM_TESTS AND FLINT_ENABLE_LUA)
    add_executable(sensor_core_tests tests/sensor_core.cpp)
    target_link_libraries(sensor_core_tests PRIVATE flint_platform)
    add_test(NAME sensor_core COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_sensor_core.py $<TARGET_FILE:sensor_core_tests>)
    set_tests_properties(sensor_core PROPERTIES TIMEOUT 30 ENVIRONMENT
        "FLINT_FACTORY_DIR=${FLINT_FACTORY_DIR};PYTHONDONTWRITEBYTECODE=1;TMPDIR=${CMAKE_CURRENT_SOURCE_DIR}/temp;TEMP=${CMAKE_CURRENT_SOURCE_DIR}/temp;TMP=${CMAKE_CURRENT_SOURCE_DIR}/temp")
endif()
if(FLINT_PLATFORM_TESTS AND FLINT_SDK_TOOLS AND FLINT_ENABLE_LUA)
    add_test(NAME sensor_tooling COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_sensor_tooling.py
        $<TARGET_FILE:ignite-run> $<TARGET_FILE:ignite-check>)
    set_tests_properties(sensor_tooling PROPERTIES TIMEOUT 30 ENVIRONMENT
        "PYTHONDONTWRITEBYTECODE=1;TMPDIR=${CMAKE_CURRENT_SOURCE_DIR}/temp;TEMP=${CMAKE_CURRENT_SOURCE_DIR}/temp;TMP=${CMAKE_CURRENT_SOURCE_DIR}/temp")
    add_test(NAME background_tooling COMMAND ${Python3_EXECUTABLE} -B
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_background_tooling.py
        $<TARGET_FILE:ignite-run> $<TARGET_FILE:ignite-check>)
    set_tests_properties(background_tooling PROPERTIES TIMEOUT 60 ENVIRONMENT
        "PYTHONDONTWRITEBYTECODE=1;TMPDIR=${CMAKE_CURRENT_SOURCE_DIR}/temp;TEMP=${CMAKE_CURRENT_SOURCE_DIR}/temp;TMP=${CMAKE_CURRENT_SOURCE_DIR}/temp")
endif()

if(FLINT_PLATFORM_TESTS AND FLINT_ENABLE_LUA)
    add_executable(service_runtime_tests tests/service_runtime.cpp)
    target_link_libraries(service_runtime_tests PRIVATE flint_platform)
    add_test(NAME service_isolation COMMAND service_runtime_tests "${FLINT_EXAMPLES_DIR}/thermometer-service/sample.ignit")
    set_tests_properties(service_isolation PROPERTIES TIMEOUT 15)
    add_executable(background_core_tests tests/background_core.cpp)
    target_link_libraries(background_core_tests PRIVATE flint_platform)
    add_test(NAME background_core COMMAND ${Python3_EXECUTABLE} -B
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_background_core.py $<TARGET_FILE:background_core_tests>)
    add_test(NAME factory_index COMMAND ${Python3_EXECUTABLE} -B
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_background_core.py $<TARGET_FILE:background_core_tests> --factory-index)
    set_tests_properties(background_core factory_index PROPERTIES TIMEOUT 60 ENVIRONMENT
        "FLINT_FACTORY_DIR=${FLINT_FACTORY_DIR};PYTHONDONTWRITEBYTECODE=1;TMPDIR=${CMAKE_CURRENT_SOURCE_DIR}/temp;TEMP=${CMAKE_CURRENT_SOURCE_DIR}/temp;TMP=${CMAKE_CURRENT_SOURCE_DIR}/temp")
endif()
