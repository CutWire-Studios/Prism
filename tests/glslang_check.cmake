# Compiles every built-in shader effect with glslangValidator, which catches GLSL errors the
# runtime only reports on a machine with a GL context. Registered by tests/CMakeLists.txt when
# glslangValidator is found; required -D: TEST_EXE, GLSLANG, OUT.

if(NOT TEST_EXE OR NOT GLSLANG OR NOT OUT)
    message(FATAL_ERROR "glslang_check.cmake needs TEST_EXE, GLSLANG and OUT")
endif()

file(REMOVE_RECURSE "${OUT}")

# dumpSources writes one .frag per effect; offscreen because it needs no GL context to do it.
execute_process(
    COMMAND "${CMAKE_COMMAND}" -E env
            "PRISM_DUMP_SHADERS=${OUT}" "QT_QPA_PLATFORM=offscreen"
            "${TEST_EXE}" dumpSources
    RESULT_VARIABLE _dump_rv
    OUTPUT_VARIABLE _dump_out
    ERROR_VARIABLE  _dump_out)
if(_dump_rv)
    message(FATAL_ERROR "dumping the shader sources failed (exit ${_dump_rv}):\n${_dump_out}")
endif()

file(GLOB _frags "${OUT}/*.frag")
if(NOT _frags)
    message(FATAL_ERROR "no shaders were dumped to ${OUT}")
endif()

# The shaders carry no #version on purpose, so glslang compiles them as GLSL 1.10 — the same
# dialect the desktop compatibility profile gives them at runtime.
set(_failed "")
foreach(_frag IN LISTS _frags)
    execute_process(
        COMMAND "${GLSLANG}" -S frag "${_frag}"
        RESULT_VARIABLE _rv
        OUTPUT_VARIABLE _out
        ERROR_VARIABLE  _out)
    if(_rv)
        get_filename_component(_name "${_frag}" NAME)
        string(APPEND _failed "\n${_name}:\n${_out}")
    endif()
endforeach()

if(_failed)
    message(FATAL_ERROR "glslangValidator rejected shader effects:${_failed}")
endif()

list(LENGTH _frags _count)
message(STATUS "glslangValidator compiled ${_count} shader effects")
