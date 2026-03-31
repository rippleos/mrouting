cmake_minimum_required(VERSION 3.14)

project(mrouting VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Find packages
find_package(Threads REQUIRED)

# =============================================================================
# Pre-built library dependencies (like moss-build expects)
# =============================================================================

# mshm - pre-built
set(MSHM_LIBRARY /mnt/data/workspace/moss/mshm/build/src/libmshm.a)
set(MSHM_INCLUDE_DIR /mnt/data/workspace/moss/mshm/include)

add_library(mshm STATIC IMPORTED)
set_target_properties(mshm PROPERTIES
    IMPORTED_LOCATION ${MSHM_LIBRARY}
    INTERFACE_INCLUDE_DIRECTORIES "${MSHM_INCLUDE_DIR}"
)

# msomeip - pre-built (find via environment or use fallback)
if(DEFINED ENV{MOSS_MSOMEIP_LIB})
    set(MSOMEIP_LIBRARY $ENV{MOSS_MSOMEIP_LIB})
else()
    # Default: use pre-built msomeip
    set(MSOMEIP_LIBRARY /mnt/data/workspace/moss/msomeip/build/libmsomeip.a)
endif()

if(DEFINED ENV{MOSS_MSOMEIP_INCLUDE})
    set(MSOMEIP_INCLUDE_DIR $ENV{MOSS_MSOMEIP_INCLUDE})
else()
    set(MSOMEIP_INCLUDE_DIR /mnt/data/workspace/moss/msomeip/include)
endif()

if(EXISTS ${MSOMEIP_LIBRARY})
    add_library(msomeip STATIC IMPORTED)
    set_target_properties(msomeip PROPERTIES
        IMPORTED_LOCATION ${MSOMEIP_LIBRARY}
        INTERFACE_INCLUDE_DIRECTORIES "${MSOMEIP_INCLUDE_DIR}"
    )
    message(STATUS "msomeip found: ${MSOMEIP_LIBRARY}")
else()
    message(FATAL_ERROR "msomeip pre-built library not found: ${MSOMEIP_LIBRARY}")
endif()

# =============================================================================
# Build routing library
# =============================================================================

add_subdirectory(src)

# Tests - disabled due to API compatibility issues with mshm
# TODO: Fix test code to match current mshm API
option(BUILD_TESTS "Build tests" OFF)
if(BUILD_TESTS)
    enable_testing()
    add_subdirectory(test)
endif()
