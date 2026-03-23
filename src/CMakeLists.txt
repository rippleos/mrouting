cmake_minimum_required(VERSION 3.14)

# Source files for mrouting
set(MROUTING_SOURCES
    message.cpp
    shm_interface.cpp
    route_table.cpp
    endpoint_manager.cpp
    sd_handler.cpp
    route_manager.cpp
)

# Create mrouting library
add_library(mrouting_lib STATIC
    ${MROUTING_SOURCES}
)

target_include_directories(mrouting_lib
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/../include>
        $<INSTALL_INTERFACE:include>
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(mrouting_lib
    PUBLIC
        msomeip
        mshm
        Threads::Threads
)

target_compile_options(mrouting_lib PRIVATE
    -Wall -Wextra -Wpedantic
    $<$<CONFIG:Debug>:-g -O0>
    $<$<CONFIG:Release>:-O3>
)

# Create mrouting executable
add_executable(mrouting
    main.cpp
)

target_link_libraries(mrouting
    PRIVATE
        mrouting_lib
)

# Install targets
install(TARGETS mrouting mrouting_lib
    ARCHIVE DESTINATION lib
    LIBRARY DESTINATION lib
    RUNTIME DESTINATION bin
)

install(DIRECTORY ../include/mrouting/
    DESTINATION include/mrouting
)
