# glslang emits dependencies of the actual preprocessed shader, including
# nested includes. Ninja supports DEPFILE since before our minimum CMake;
# newer Makefile generators support it as well. Older toolchains have a
# conservative fallback that still detects all shared include edits.
execute_process(COMMAND "${OPTICRAFT_GLSLANG_VALIDATOR}" --help
                OUTPUT_VARIABLE oc_glslang_help ERROR_VARIABLE oc_glslang_help_err)
set(oc_shader_depfile OFF)
if("${oc_glslang_help}${oc_glslang_help_err}" MATCHES "--depfile")
    if(CMAKE_GENERATOR MATCHES "Ninja" OR
       (CMAKE_VERSION VERSION_GREATER_EQUAL 3.20 AND CMAKE_GENERATOR MATCHES "Makefiles"))
        set(oc_shader_depfile ON)
    endif()
endif()
if(NOT oc_shader_depfile)
    file(GLOB_RECURSE oc_shader_fallback_headers CONFIGURE_DEPENDS
        "${OC_VK_SHADER_DIR}/*.glsl")
endif()

function(oc_compile_vulkan_shader input output)
    if(oc_shader_depfile)
        add_custom_command(OUTPUT "${output}"
            COMMAND ${CMAKE_COMMAND} -E make_directory "${OC_VK_SPV_DIR}"
            COMMAND "${OPTICRAFT_GLSLANG_VALIDATOR}" -V --target-env vulkan1.2
                "-I${OC_VK_SHADER_DIR}" ${ARGN} --depfile "${output}.d" -o "${output}" "${input}"
            DEPENDS "${input}"
            DEPFILE "${output}.d"
            VERBATIM)
    else()
        add_custom_command(OUTPUT "${output}"
            COMMAND ${CMAKE_COMMAND} -E make_directory "${OC_VK_SPV_DIR}"
            COMMAND "${OPTICRAFT_GLSLANG_VALIDATOR}" -V --target-env vulkan1.2
                "-I${OC_VK_SHADER_DIR}" ${ARGN} -o "${output}" "${input}"
            DEPENDS "${input}" ${oc_shader_fallback_headers}
            VERBATIM)
    endif()
endfunction()
