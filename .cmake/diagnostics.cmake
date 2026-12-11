message(STATUS "[DIAGNOSTICS] Enabling diagnostic codes generation...")

include(FetchContent)

file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/diag_codes_generated")

set(JUG_DIAG_CODES_DIR "${CMAKE_CURRENT_LIST_DIR}/../utility/diag_codes")
set(CPP_DIAGCODES_SCAN_DIR ${CMAKE_BINARY_DIR}/..)
set(CPP_DIAGCODES_OUTPUT_DIR ${CMAKE_BINARY_DIR}/diag_codes_generated)
set(CPP_DIAGCODES_OUTPUT_FILENAME DiagCodes.hpp)
set(CPP_DIAGCODES_FILE "${CPP_DIAGCODES_OUTPUT_DIR}/${CPP_DIAGCODES_OUTPUT_FILENAME}")

# Diagnostics
if(DEFINED CPP_DIAGCODES_SCAN_DIR AND NOT TARGET JugGlobalDiagnostics)
    # install npm deps if missing
    if(NOT EXISTS "${JUG_DIAG_CODES_DIR}/node_modules/tree-sitter-cli")
        message(STATUS "[DIAGNOSTICS] Installing npm dependencies in ${JUG_DIAG_CODES_DIR}...")
        execute_process(
            COMMAND "${NPM_EXECUTABLE}" install
            WORKING_DIRECTORY "${JUG_DIAG_CODES_DIR}"
            RESULT_VARIABLE _diag_npm_res
        )
        if(NOT _diag_npm_res EQUAL 0)
            message(FATAL_ERROR "[DIAGNOSTICS] 'npm install' failed in ${JUG_DIAG_CODES_DIR}")
        endif()
    endif() 
   
    # Grab all .diag files
    file(GLOB_RECURSE DIAG_FILES CONFIGURE_DEPENDS "${CPP_DIAGCODES_SCAN_DIR}/*.diag")

    add_custom_command(
        OUTPUT "${CPP_DIAGCODES_FILE}"
        COMMAND "${NODE_EXECUTABLE}"
            "${JUG_DIAG_CODES_DIR}/scripts/generate.js"
            "${CPP_DIAGCODES_OUTPUT_DIR}"
            "${CPP_DIAGCODES_OUTPUT_FILENAME}"
            "${CPP_DIAGCODES_SCAN_DIR}"
        DEPENDS
            ${DIAG_FILES}
            "${JUG_DIAG_CODES_DIR}/grammar.js"
            "${JUG_DIAG_CODES_DIR}/scripts/parser.js"
            "${JUG_DIAG_CODES_DIR}/scripts/generate.js"
        COMMENT "[DIAGNOSTICS] Generating ${CPP_DIAGCODES_OUTPUT_FILENAME}..."
        VERBATIM
    )
    # Trigger the generation process
    add_custom_target(GenerateDiagCodes ALL
        DEPENDS ${CPP_DIAGCODES_FILE}
    )

    # Expose generated header directory to downstream targets
    if(NOT TARGET JugGlobalDiagnostics)
        add_library(JugGlobalDiagnostics INTERFACE)
        target_include_directories(JugGlobalDiagnostics INTERFACE "${CPP_DIAGCODES_OUTPUT_DIR}")
        add_dependencies(JugGlobalDiagnostics GenerateDiagCodes)
    endif()
endif()
