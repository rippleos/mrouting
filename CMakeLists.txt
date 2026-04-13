cmake_minimum_required(VERSION 3.14)

option(BUILD_SHARED_LIBS "Build shared libraries" ON)
option(MROUTING_BUILD_TESTS "Build tests" OFF)

project(mrouting VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Threads REQUIRED)
find_package(mshm REQUIRED)
find_package(msomeip REQUIRED)

include(CMakePackageConfigHelpers)
include(GNUInstallDirs)

set(MROUTING_SOURCES
    src/message.cpp
    src/shm_interface.cpp
    src/route_table.cpp
    src/endpoint_manager.cpp
    src/sd_handler.cpp
    src/route_manager.cpp
    src/config.cpp
    src/network_transport.cpp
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
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
)

target_link_libraries(mrouting PUBLIC
    Threads::Threads
    mshm::mshm
    msomeip::msomeip
)

# Export mrouting target
export(TARGETS mrouting NAMESPACE mrouting:: FILE mroutingTargets.cmake)

install(TARGETS mrouting
    EXPORT mroutingTargets
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)

install(EXPORT mroutingTargets
    FILE mroutingTargets.cmake
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/mrouting
)

install(DIRECTORY include/mrouting/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/mrouting)

configure_package_config_file(
    ${CMAKE_CURRENT_SOURCE_DIR}/cmake/mroutingConfig.cmake.in
    ${CMAKE_CURRENT_BINARY_DIR}/cmake/mroutingConfig.cmake
    INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/mrouting
)

install(FILES ${CMAKE_CURRENT_BINARY_DIR}/cmake/mroutingConfig.cmake
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/mrouting
)

if(MROUTING_BUILD_TESTS)
    enable_testing()
    add_subdirectory(test)
endif()
