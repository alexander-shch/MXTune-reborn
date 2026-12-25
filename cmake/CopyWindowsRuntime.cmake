if(NOT DEFINED RUNTIME_DIR OR NOT DEFINED BUNDLE_DIR OR NOT IS_DIRECTORY "${BUNDLE_DIR}")
    message(FATAL_ERROR "A valid VST3 bundle directory is required")
endif()

# Static triplets have no runtime DLL directory.
if(IS_DIRECTORY "${RUNTIME_DIR}")
    file(GLOB runtime_dlls "${RUNTIME_DIR}/*.dll")
    foreach(dll IN LISTS runtime_dlls)
        execute_process(COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${dll}" "${BUNDLE_DIR}"
            COMMAND_ERROR_IS_FATAL ANY)
    endforeach()
endif()
