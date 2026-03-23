cmake_minimum_required(VERSION 3.14)

project(mrouting VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Find packages
find_package(Threads REQUIRED)

# Use pre-built mshm library
set(MSHM_LIBRARY /mnt/data/workspace/moss/mshm/build/src/libmshm.a)
set(MSHM_INCLUDE_DIR /mnt/data/workspace/moss/mshm/include)

# Create imported target for mshm
add_library(mshm STATIC IMPORTED)
set_target_properties(mshm PROPERTIES
    IMPORTED_LOCATION ${MSHM_LIBRARY}
    INTERFACE_INCLUDE_DIRECTORIES "${MSHM_INCLUDE_DIR}"
)

# Build msomeip if not built
if(NOT TARGET msomeip)
    add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../msomeip/msomeip ${CMAKE_BINARY_DIR}/msomeip)
endif()

# Add subdirectory for sources
add_subdirectory(src)

# Tests
option(BUILD_TESTS "Build tests" ON)
if(BUILD_TESTS)
    add_subdirectory(test)
endif()
