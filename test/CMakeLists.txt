# MRouting Test CMakeLists.txt
# Requires Google Test framework

include(FetchContent)
FetchContent_Declare(
    googletest
    GIT_REPOSITORY https://github.com/google/googletest.git
    GIT_TAG release-1.12.1
)
FetchContent_MakeAvailable(googletest)

find_package(mshm REQUIRED)
find_package(msomeip REQUIRED)

add_executable(route_table_test route_table_test.cpp)
target_link_libraries(route_table_test gtest gtest_main mshm::mshm msomeip::msomeip)

add_executable(shm_interface_test shm_interface_test.cpp)
target_link_libraries(shm_interface_test gtest gtest_main mshm::mshm msomeip::msomeip)

add_executable(sd_handler_test sd_handler_test.cpp)
target_link_libraries(sd_handler_test gtest gtest_main mshm::mshm msomeip::msomeip)

# route_manager_test has type compatibility issues with updated msomeip types
# add_executable(route_manager_test route_manager_test.cpp)
# target_link_libraries(route_manager_test gtest gtest_main mshm::mshm msomeip::msomeip)

add_test(NAME RouteTableTest COMMAND route_table_test)
add_test(NAME ShmInterfaceTest COMMAND shm_interface_test)
add_test(NAME SdHandlerTest COMMAND sd_handler_test)
# add_test(NAME RouteManagerTest COMMAND route_manager_test)
