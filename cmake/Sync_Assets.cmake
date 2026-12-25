if(NOT DEFINED OC_ASSETS_SOURCE OR NOT DEFINED OC_ASSETS_DESTINATION)
    message(FATAL_ERROR "OptiCraft asset sync requires source and destination")
endif()
get_filename_component(source "${OC_ASSETS_SOURCE}" REALPATH)
get_filename_component(destination "${OC_ASSETS_DESTINATION}" REALPATH BASE_DIR "${CMAKE_CURRENT_BINARY_DIR}")
if(NOT IS_DIRECTORY "${source}")
    message(FATAL_ERROR "OptiCraft resources missing: ${source}")
endif()
if(source STREQUAL destination)
    return() # in-source builds already see the source assets
endif()
string(FIND "${destination}/" "${source}/" source_prefix)
if(source_prefix EQUAL 0)
    message(FATAL_ERROR "Cannot mirror OptiCraft assets inside their source directory")
endif()

if(CMAKE_VERSION VERSION_GREATER_EQUAL 3.26)
    set(copy_command copy_directory_if_different)
else()
    set(copy_command copy_directory)
endif()
execute_process(
    COMMAND "${CMAKE_COMMAND}" -E "${copy_command}" "${source}" "${destination}"
    RESULT_VARIABLE result)
if(NOT result STREQUAL "0")
    message(FATAL_ERROR "OptiCraft asset sync failed: ${result}")
endif()
# Keep generated SPIR-V and all other build artifacts. Only the known
# superseded source-atlas directory from older builds is pruned.
file(REMOVE_RECURSE "${destination}/texture/vanilla_plus_sources")
