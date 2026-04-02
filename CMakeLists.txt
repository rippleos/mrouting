cmake_minimum_required(VERSION 3.14)

option(BUILD_SHARED_LIBS "Build shared libraries" ON)

project(mrouting VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Threads REQUIRED)

# Create mshm imported target using relative paths
set(MSHM_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../mshm" CACHE PATH "mshm root directory")
if(EXISTS "${MSHM_ROOT}/build/src/libmshm.so")
    set(MSHM_LIBRARY "${MSHM_ROOT}/build/src/libmshm.so")
else()
    set(MSHM_LIBRARY "${MSHM_ROOT}/src/libmshm.so")
endif()
set(MSHM_INCLUDE_DIR "${MSHM_ROOT}/include")
add_library(mshm::mshm SHARED IMPORTED)
set_target_properties(mshm::mshm PROPERTIES
    IMPORTED_LOCATION "${MSHM_LIBRARY}"
    INTERFACE_INCLUDE_DIRECTORIES "${MSHM_INCLUDE_DIR}"
)

# Create msomeip imported target using relative paths
set(MSOMEIP_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../msomeip" CACHE PATH "msomeip root directory")
if(EXISTS "${MSOMEIP_ROOT}/build/libmsomeip.so")
    set(MSOMEIP_LIBRARY "${MSOMEIP_ROOT}/build/libmsomeip.so")
else()
    set(MSOMEIP_LIBRARY "${MSOMEIP_ROOT}/src/libmsomeip.so")
endif()
set(MSOMEIP_INCLUDE_DIR "${MSOMEIP_ROOT}/include")
add_library(msomeip::msomeip SHARED IMPORTED)
set_target_properties(msomeip::msomeip PROPERTIES
    IMPORTED_LOCATION "${MSOMEIP_LIBRARY}"
    INTERFACE_INCLUDE_DIRECTORIES "${MSOMEIP_INCLUDE_DIR}"
)

# Source files
set(MROUTING_SOURCES
    src/message.cpp
    src/shm_interface.cpp
    src/route_table.cpp
    src/endpoint_manager.cpp
    src/sd_handler.cpp
    src/route_manager.cpp
)

if(BUILD_SHARED_LIBS)
    add_library(mrouting SHARED ${MROUTING_SOURCES})
    set_target_properties(mrouting PROPERTIES
        VERSION ${PROJECT_VERSION}
        SOVERSION 1
        POSITION_INDEPENDENT_CODE ON
    )
else()
    add_library(mrouting STATIC ${MROUTING_SOURCES})
    set_target_properties(mrouting PROPERTIES
        VERSION ${PROJECT_VERSION}
        SOVERSION 1
    )
endif()

target_include_directories(mrouting PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${MSHM_INCLUDE_DIR}
    ${MSOMEIP_INCLUDE_DIR}
)

target_link_libraries(mrouting PUBLIC
    Threads::Threads
    mshm::mshm
    msomeip::msomeip
)

install(TARGETS mrouting
    LIBRARY DESTINATION lib
    ARCHIVE DESTINATION lib
)

install(DIRECTORY include/ DESTINATION include)
