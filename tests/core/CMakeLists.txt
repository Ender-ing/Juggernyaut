# Basic info
cmake_minimum_required(VERSION 4.2 FATAL_ERROR)
project(juggernyaut_tests_core)
set(JUG_TESTS_CORE ON CACHE BOOL "Test tracking" FORCE)

# Stop build when errors occur
set(CMAKE_ERROR_ON_ABSOLUTE_INSTALL_DESTINATION ON)
dep_check()

# Add tests
add_test_target(JugTestsCore ${CMAKE_CURRENT_LIST_DIR})
target_sources_search(JugTestsCore ${CMAKE_CURRENT_LIST_DIR}/parser/*.cpp TRUE)

# Link core libraries under test
add_dependencies(JugTestsCore JuggernyautParserLibrary)
target_link_libraries(JugTestsCore PRIVATE JuggernyautParserLibrary)
target_include_directories(JugTestsCore SYSTEM PRIVATE
    ${JUG_DEPENDENCIES_DIR}/tree-sitter/lib/include
    ${JUG_DEPENDENCIES_DIR}/cpp-tree-sitter/include
)
