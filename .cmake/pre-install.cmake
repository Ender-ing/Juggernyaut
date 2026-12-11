message(STATUS "[INSTALL] Setting up install configs...")

include(GNUInstallDirs)

file(TO_CMAKE_PATH "${JUG_DIST_DIR}/${JUG_BINARY_MODE}/${JUG_BINARY_PLATFORM}" JUG_DIST_FINAL_DIR)
set(CMAKE_INSTALL_PREFIX "${JUG_DIST_FINAL_DIR}" CACHE PATH "Installation Prefix" FORCE)

set(CMAKE_INSTALL_BINDIR "bin" CACHE PATH "" FORCE)
if (WIN32)
    set(CMAKE_INSTALL_LIBDIR "bin" CACHE PATH "" FORCE)
else()
    set(CMAKE_INSTALL_LIBDIR "lib" CACHE PATH "" FORCE)
endif()

# Fix RPATH issues
if(APPLE)
    set(CMAKE_INSTALL_RPATH "@executable_path/../lib")
elseif(UNIX AND NOT APPLE)
    set(CMAKE_INSTALL_RPATH "\$ORIGIN/../lib")
endif()

# External deps
set(LSP_INSTALL OFF CACHE BOOL "" FORCE)
#set(MI_INSTALL_TOPLEVEL ON CACHE BOOL "" FORCE)
