find_package(Qt6 REQUIRED COMPONENTS Test)

# onnxruntime.dll is copied next to prism.exe, never next to the test executables, which live in
# tests/. A test whose link pulled in the segmentation objects then cannot start at all on Windows
# — the loader fails with STATUS_DLL_NOT_FOUND (0xc0000135) before main() runs, which looks like a
# crash rather than a missing file. Put its directory on the tests' PATH instead of copying the DLL
# once per test target.
set(PRISM_TEST_DLL_DIRS "")
if(WIN32 AND PRISM_HAVE_SEGMENTATION AND ONNXRUNTIME_RUNTIME_LIBS)
    list(GET ONNXRUNTIME_RUNTIME_LIBS 0 _prism_onnx_lib)
    get_filename_component(_prism_onnx_dir "${_prism_onnx_lib}" DIRECTORY)
    list(APPEND PRISM_TEST_DLL_DIRS "${_prism_onnx_dir}")
endif()

function(prism_add_test name)
    qt_add_executable(${name} ${name}.cpp)
    target_link_libraries(${name} PRIVATE prism_core Qt6::Test prism_warnings)
    if("QML" IN_LIST ARGN)
        target_link_libraries(${name} PRIVATE prism_qml)
    endif()
    target_include_directories(${name} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    if(PRISM_TEST_DLL_DIRS)
        set_tests_properties(${name} PROPERTIES
            ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${PRISM_TEST_DLL_DIRS}")
    endif()
    if(WIN32)
        # Copy every runtime DLL the linker knows this test needs. Naming the missing one is not
        # possible from the outside: the loader fails with STATUS_DLL_NOT_FOUND (0xc0000135) before
        # main() runs and reports no file name, and putting one guessed directory on PATH did not
        # fix it. TARGET_RUNTIME_DLLS covers everything reached through an imported shared target,
        # which the PATH entry above does not.
        add_custom_command(TARGET ${name} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    $<TARGET_RUNTIME_DLLS:${name}> $<TARGET_FILE_DIR:${name}>
            COMMAND_EXPAND_LISTS
            VERBATIM)
    endif()
endfunction()

prism_add_test(test_recording)
prism_add_test(test_videoencoder)
prism_add_test(test_take_manifest)
prism_add_test(test_take_recovery)
prism_add_test(test_disk_space)
prism_add_test(test_diagnostics)
prism_add_test(test_cursor_track)
prism_add_test(test_autozoom)
prism_add_test(test_compose_render)
prism_add_test(test_audio_mixdown)
prism_add_test(test_offline_render)
prism_add_test(test_compose_graph QML)
prism_add_test(test_take_recorder QML)
prism_add_test(test_workspaces QML)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    prism_add_test(test_evdev_keymap)
endif()
prism_add_test(test_input_keymaps)
prism_add_test(test_capture_exclusion)
prism_add_test(test_camerasource)
prism_add_test(test_sources)
prism_add_test(test_sharedpool)
prism_add_test(test_audio)
prism_add_test(test_audiofx)
prism_add_test(test_persistence)
prism_add_test(test_hotkeys)
prism_add_test(test_thumbhelper)
prism_add_test(test_packaging)
prism_add_test(test_remotecontrol)
prism_add_test(test_osc QML)
prism_add_test(test_mainwindowutils)
prism_add_test(test_processnodes)
prism_add_test(test_nodecatalog QML)
prism_add_test(test_mcp QML)
prism_add_test(test_show QML)
prism_add_test(test_scripting)
prism_add_test(test_media)
prism_add_test(test_skiarender)
prism_add_test(test_clipgraph)
prism_add_test(test_modulators)
prism_add_test(test_compositor)
prism_add_test(test_generators)
prism_add_test(test_shadereffects)
target_compile_definitions(test_shadereffects PRIVATE PRISM_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data")
target_compile_definitions(test_persistence PRIVATE PRISM_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data")

find_program(GLSLANG_VALIDATOR glslangValidator)
if(GLSLANG_VALIDATOR)
    add_test(NAME test_shadereffects_glslang
        COMMAND ${CMAKE_COMMAND}
            "-DTEST_EXE=$<TARGET_FILE:test_shadereffects>"
            "-DGLSLANG=${GLSLANG_VALIDATOR}"
            "-DOUT=${CMAKE_CURRENT_BINARY_DIR}/shadereffects_dump"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/glslang_check.cmake")
endif()
