# MRouting Test CMakeLists.txt
# Requires Google Test framework

find_package(GTest REQUIRED)

# Include directories for mock headers
include_directories(${GTEST_INCLUDE_DIRS})
include_directories(/mnt/data/workspace/moss/msomeip/include)
include_directories(/mnt/data/workspace/moss/mshm/include)

# Build test executables
add_executable(route_table_test route_table_test.cpp)
target_link_libraries(route_table_test GTest::gtest GTest::gtest_main)
target_link_libraries(route_table_test mshm)

add_executable(shm_interface_test shm_interface_test.cpp)
target_link_libraries(shm_interface_test GTest::gtest GTest::gtest_main)
target_link_libraries(shm_interface_test mshm)

add_executable(sd_handler_test sd_handler_test.cpp)
target_link_libraries(sd_handler_test GTest::gtest GTest::gtest_main)
target_link_libraries(sd_handler_test mshm)

add_executable(route_manager_test route_manager_test.cpp)
target_link_libraries(route_manager_test GTest::gtest GTest::gtest_main)
target_link_libraries(route_manager_test mshm)

# Register tests with CTest
add_test(NAME RouteTableTest COMMAND route_table_test)
add_test(NAME ShmInterfaceTest COMMAND shm_interface_test)
add_test(NAME SdHandlerTest COMMAND sd_handler_test)
add_test(NAME RouteManagerTest COMMAND route_manager_test)
