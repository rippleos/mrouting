/**
 * @file shm_interface_test.cpp
 * @brief Unit tests for ShmInterface component
 *
 * Tests shared memory creation/destruction, command/response queue operations,
 * and notification mechanism.
 */

#include <gtest/gtest.h>
#include <cstring>
#include <atomic>
#include <thread>
#include <chrono>
#include <vector>
#include <mutex>
#include <condition_variable>

extern "C" {
#include "shm/shm_api.h"
}

// ============================================================================
// Test Fixtures
// ============================================================================

class ShmInterfaceTest : public ::testing::Test {
protected:
    void SetUp() override {
        // Ensure clean state
        shm_destroy(test_shm_name_);
    }

    void TearDown() override {
        // Cleanup
        if (handle_) {
            shm_close(&handle_);
            handle_ = nullptr;
        }
        shm_destroy(test_shm_name_);
    }

    const char* test_shm_name_ = "/mrouting_test_shm";
    shm_handle_t handle_ = nullptr;
};

// ============================================================================
// Test Cases: Shared Memory Creation/Destruction
// ============================================================================

/**
 * @test Test creating shared memory
 *
 * Verifies that a shared memory region can be created with valid parameters.
 */
TEST_F(ShmInterfaceTest, Create_ValidParams_Success) {
    shm_error_t err = shm_create(
        test_shm_name_,
        4096,
        (shm_permission_t)(SHM_PERM_READ | SHM_PERM_WRITE),
        (shm_flags_t)SHM_FLAG_CREATE,
        &handle_);

    EXPECT_EQ(err, SHM_OK);
    EXPECT_NE(handle_, nullptr);
}

/**
 * @test Test shared memory already exists detection
 *
 * When creating shared memory that already exists without EXCL flag,
 * it should succeed and return the existing memory.
 */
TEST_F(ShmInterfaceTest, Create_AlreadyExists_NoExclFlag_Success) {
    // First creation
    shm_error_t err = shm_create(
        test_shm_name_,
        4096,
        (shm_permission_t)(SHM_PERM_READ | SHM_PERM_WRITE),
        (shm_flags_t)SHM_FLAG_CREATE,
        &handle_);
    ASSERT_EQ(err, SHM_OK);

    // Second creation without EXCL should open existing
    shm_handle_t handle2 = nullptr;
    err = shm_create(
        test_shm_name_,
        4096,
        (shm_permission_t)(SHM_PERM_READ | SHM_PERM_WRITE),
        (shm_flags_t)SHM_FLAG_CREATE,
        &handle2);

    EXPECT_EQ(err, SHM_OK);
    EXPECT_NE(handle2, nullptr);
    shm_close(&handle2);
}

/**
 * @test Test creating duplicate shared memory with EXCL flag fails
 *
 * Creating shared memory with EXCL flag when it already exists should fail.
 */
TEST_F(ShmInterfaceTest, Create_DuplicateWithExclFlag_Fails) {
    // First creation
    shm_error_t err = shm_create(
        test_shm_name_,
        4096,
        (shm_permission_t)(SHM_PERM_READ | SHM_PERM_WRITE),
        (shm_flags_t)(SHM_FLAG_CREATE | SHM_FLAG_EXCL),
        &handle_);
    ASSERT_EQ(err, SHM_OK);

    // Second creation with EXCL should fail
    shm_handle_t handle2 = nullptr;
    err = shm_create(
        test_shm_name_,
        4096,
        (shm_permission_t)(SHM_PERM_READ | SHM_PERM_WRITE),
        (shm_flags_t)(SHM_FLAG_CREATE | SHM_FLAG_EXCL),
        &handle2);

    EXPECT_EQ(err, SHM_ERR_ALREADY_EXISTS);
    EXPECT_EQ(handle2, nullptr);
}

/**
 * @test Test destroying non-existent shared memory
 *
 * Attempting to destroy shared memory that doesn't exist should fail.
 */
TEST_F(ShmInterfaceTest, Destroy_NonExistent_Fails) {
    shm_error_t err = shm_destroy("/non_existent_shm");
    EXPECT_EQ(err, SHM_ERR_NOT_FOUND);
}

/**
 * @test Test destroying existing shared memory
 *
 * A successfully created shared memory region should be destroyed successfully.
 */
TEST_F(ShmInterfaceTest, Destroy_Existing_Success) {
    // Create first
    shm_error_t err = shm_create(
        test_shm_name_,
        4096,
        (shm_permission_t)(SHM_PERM_READ | SHM_PERM_WRITE),
        (shm_flags_t)SHM_FLAG_CREATE,
        &handle_);
    ASSERT_EQ(err, SHM_OK);
    shm_close(&handle_);
    handle_ = nullptr;

    // Then destroy
    err = shm_destroy(test_shm_name_);
    EXPECT_EQ(err, SHM_OK);
}

// ============================================================================
// Test Cases: Data Pointer Access
// ============================================================================

/**
 * @test Test getting data pointer from created shared memory
 *
 * Verifies that shm_get_data_ptr returns a valid pointer to the shared memory.
 */
TEST_F(ShmInterfaceTest, GetDataPtr_AfterCreate_ValidPointer) {
    shm_error_t err = shm_create(
        test_shm_name_,
        4096,
        (shm_permission_t)(SHM_PERM_READ | SHM_PERM_WRITE),
        (shm_flags_t)SHM_FLAG_CREATE,
        &handle_);
    ASSERT_EQ(err, SHM_OK);

    void* data_ptr = shm_get_data_ptr(handle_);
    EXPECT_NE(data_ptr, nullptr);
}

/**
 * @test Test getting data pointer from joined shared memory
 *
 * A process that joins existing shared memory should also get a valid pointer.
 */
TEST_F(ShmInterfaceTest, GetDataPtr_AfterJoin_ValidPointer) {
    // Create in first "process" (main thread)
    shm_error_t err = shm_create(
        test_shm_name_,
        4096,
        (shm_permission_t)(SHM_PERM_READ | SHM_PERM_WRITE),
        (shm_flags_t)SHM_FLAG_CREATE,
        &handle_);
    ASSERT_EQ(err, SHM_OK);

    // Join from another handle
    shm_handle_t handle2 = nullptr;
    err = shm_join(test_shm_name_, (shm_permission_t)(SHM_PERM_READ | SHM_PERM_WRITE), &handle2);
    ASSERT_EQ(err, SHM_OK);

    void* data_ptr = shm_get_data_ptr(handle2);
    EXPECT_NE(data_ptr, nullptr);

    shm_close(&handle2);
}

/**
 * @test Test data size is correct
 *
 * Verifies that the data size returned matches what was specified at creation.
 */
TEST_F(ShmInterfaceTest, GetDataSize_AfterCreate_CorrectSize) {
    size_t expected_size = 8192;
    shm_error_t err = shm_create(
        test_shm_name_,
        expected_size,
        (shm_permission_t)(SHM_PERM_READ | SHM_PERM_WRITE),
        (shm_flags_t)SHM_FLAG_CREATE,
        &handle_);
    ASSERT_EQ(err, SHM_OK);

    size_t actual_size = shm_get_data_size(handle_);
    EXPECT_EQ(actual_size, expected_size);
}

// ============================================================================
// Test Cases: Notification Mechanism
// ============================================================================

/**
 * @test Test getting notification file descriptor
 *
 * Verifies that shm_get_notify_fd returns a valid file descriptor.
 */
TEST_F(ShmInterfaceTest, GetNotifyFd_ValidFd) {
    shm_error_t err = shm_create(
        test_shm_name_,
        4096,
        (shm_permission_t)(SHM_PERM_READ | SHM_PERM_WRITE),
        (shm_flags_t)SHM_FLAG_CREATE,
        &handle_);
    ASSERT_EQ(err, SHM_OK);

    int fd = shm_get_notify_fd(handle_);
    EXPECT_GE(fd, 0);
}

/**
 * @test Test notification and wait
 *
 * Verifies that shm_notify signals the shared memory and shm_wait can wait for it.
 */
TEST_F(ShmInterfaceTest, NotifyThenWait_Success) {
    shm_error_t err = shm_create(
        test_shm_name_,
        4096,
        (shm_permission_t)(SHM_PERM_READ | SHM_PERM_WRITE),
        (shm_flags_t)SHM_FLAG_CREATE,
        &handle_);
    ASSERT_EQ(err, SHM_OK);

    // Write some data
    int* data = static_cast<int*>(shm_get_data_ptr(handle_));
    *data = 42;

    // Send notification
    err = shm_notify(handle_);
    EXPECT_EQ(err, SHM_OK);

    // Wait for notification with timeout
    err = shm_wait(handle_, 1000);
    EXPECT_EQ(err, SHM_OK);
}

/**
 * @test Test consume notification
 *
 * After shm_notify, shm_wait succeeds; after shm_consume_notify, wait should timeout.
 */
TEST_F(ShmInterfaceTest, ConsumeNotify_WaitTimesOut) {
    shm_error_t err = shm_create(
        test_shm_name_,
        4096,
        (shm_permission_t)(SHM_PERM_READ | SHM_PERM_WRITE),
        (shm_flags_t)SHM_FLAG_CREATE,
        &handle_);
    ASSERT_EQ(err, SHM_OK);

    // Send notification
    err = shm_notify(handle_);
    ASSERT_EQ(err, SHM_OK);

    // Wait should succeed
    err = shm_wait(handle_, 1000);
    ASSERT_EQ(err, SHM_OK);

    // Consume the notification
    err = shm_consume_notify(handle_);
    EXPECT_EQ(err, SHM_OK);

    // Second wait should timeout
    err = shm_wait(handle_, 100);
    EXPECT_EQ(err, SHM_ERR_TIMEOUT);
}

/**
 * @test Test wait without notification times out
 *
 * Waiting on shared memory without a pending notification should timeout.
 */
TEST_F(ShmInterfaceTest, WaitWithoutNotify_TimesOut) {
    shm_error_t err = shm_create(
        test_shm_name_,
        4096,
        (shm_permission_t)(SHM_PERM_READ | SHM_PERM_WRITE),
        (shm_flags_t)SHM_FLAG_CREATE,
        &handle_);
    ASSERT_EQ(err, SHM_OK);

    // Wait without any notification should timeout
    err = shm_wait(handle_, 100);
    EXPECT_EQ(err, SHM_ERR_TIMEOUT);
}

// ============================================================================
// Test Cases: Lock/Unlock Operations
// ============================================================================

/**
 * @test Test lock and unlock
 *
 * Verifies that shared memory can be locked and unlocked successfully.
 */
TEST_F(ShmInterfaceTest, LockUnlock_Success) {
    shm_error_t err = shm_create(
        test_shm_name_,
        4096,
        (shm_permission_t)(SHM_PERM_READ | SHM_PERM_WRITE),
        (shm_flags_t)SHM_FLAG_CREATE,
        &handle_);
    ASSERT_EQ(err, SHM_OK);

    // Lock should succeed
    err = shm_lock(handle_, 1000);
    EXPECT_TRUE(err == SHM_OK || err == SHM_ERR_LOCK_RECOVERED);

    // Verify locked state
    int is_locked = shm_is_locked(handle_);
    EXPECT_EQ(is_locked, 1);

    // Unlock should succeed
    err = shm_unlock(handle_);
    EXPECT_EQ(err, SHM_OK);

    // Verify unlocked state
    is_locked = shm_is_locked(handle_);
    EXPECT_EQ(is_locked, 0);
}

/**
 * @test Test try lock when already locked
 *
 * Trying to lock shared memory that is already locked should fail.
 */
TEST_F(ShmInterfaceTest, LockTry_AlreadyLocked_Fails) {
    shm_error_t err = shm_create(
        test_shm_name_,
        4096,
        (shm_permission_t)(SHM_PERM_READ | SHM_PERM_WRITE),
        (shm_flags_t)SHM_FLAG_CREATE,
        &handle_);
    ASSERT_EQ(err, SHM_OK);

    // First lock should succeed
    err = shm_lock(handle_, 1000);
    ASSERT_TRUE(err == SHM_OK || err == SHM_ERR_LOCK_RECOVERED);

    // Second try_lock should fail with timeout
    err = shm_lock_try(handle_);
    EXPECT_EQ(err, SHM_ERR_LOCK_TIMEOUT);

    // Unlock for cleanup
    shm_unlock(handle_);
}

/**
 * @test Test lock timeout
 *
 * When a lock is held by another process, waiting should timeout.
 */
TEST_F(ShmInterfaceTest, Lock_TimeoutWhenHeld) {
    // Create and lock in this process
    shm_error_t err = shm_create(
        test_shm_name_,
        4096,
        (shm_permission_t)(SHM_PERM_READ | SHM_PERM_WRITE),
        (shm_flags_t)SHM_FLAG_CREATE,
        &handle_);
    ASSERT_EQ(err, SHM_OK);

    // Lock and hold it
    err = shm_lock(handle_, -1);
    ASSERT_TRUE(err == SHM_OK || err == SHM_ERR_LOCK_RECOVERED);

    // Join from another handle and try to lock with timeout
    shm_handle_t handle2 = nullptr;
    err = shm_join(test_shm_name_, (shm_permission_t)(SHM_PERM_READ | SHM_PERM_WRITE), &handle2);
    ASSERT_EQ(err, SHM_OK);

    // Try to lock with short timeout - should timeout
    err = shm_lock(handle2, 50);
    EXPECT_EQ(err, SHM_ERR_LOCK_TIMEOUT);

    shm_close(&handle2);
    shm_unlock(handle_);
}

// ============================================================================
// Test Cases: Connection Management
// ============================================================================

/**
 * @test Test connection count
 *
 * Verifies that connection count increases when clients join.
 */
TEST_F(ShmInterfaceTest, GetConnectionCount_MultipleJoins_CountIncreases) {
    shm_error_t err = shm_create(
        test_shm_name_,
        4096,
        (shm_permission_t)(SHM_PERM_READ | SHM_PERM_WRITE),
        (shm_flags_t)SHM_FLAG_CREATE,
        &handle_);
    ASSERT_EQ(err, SHM_OK);

    // First join
    shm_handle_t handle2 = nullptr;
    err = shm_join(test_shm_name_, SHM_PERM_READ, &handle2);
    ASSERT_EQ(err, SHM_OK);

    uint32_t count = 0;
    err = shm_get_connection_count(handle_, &count);
    EXPECT_EQ(err, SHM_OK);
    EXPECT_GE(count, 2);  // At least the creator and one joiner

    shm_close(&handle2);
}

/**
 * @test Test join non-existent shared memory
 *
 * Joining shared memory that doesn't exist should fail.
 */
TEST_F(ShmInterfaceTest, Join_NonExistent_Fails) {
    shm_handle_t handle = nullptr;
    shm_error_t err = shm_join("/non_existent_shm", SHM_PERM_READ, &handle);
    EXPECT_EQ(err, SHM_ERR_NOT_FOUND);
    EXPECT_EQ(handle, nullptr);
}

// ============================================================================
// Test Cases: Read-Only Access
// ============================================================================

/**
 * @test Test read-only access
 *
 * Verifies that shared memory can be opened read-only.
 */
TEST_F(ShmInterfaceTest, Join_ReadOnly_Success) {
    // Create with read-write
    shm_error_t err = shm_create(
        test_shm_name_,
        4096,
        (shm_permission_t)(SHM_PERM_READ | SHM_PERM_WRITE),
        (shm_flags_t)SHM_FLAG_CREATE,
        &handle_);
    ASSERT_EQ(err, SHM_OK);

    // Write data
    int* data = static_cast<int*>(shm_get_data_ptr(handle_));
    *data = 12345;

    // Close and reopen as read-only
    shm_close(&handle_);

    // Join as read-only
    err = shm_join(test_shm_name_, SHM_PERM_READ, &handle_);
    ASSERT_EQ(err, SHM_OK);

    // Read data
    const int* read_data = static_cast<const int*>(shm_get_data_ptr_const(handle_));
    EXPECT_EQ(*read_data, 12345);
}

// ============================================================================
// Test Cases: Command/Response Queue Simulation
// ============================================================================

/**
 * @brief Simulated command structure for queue testing
 */
struct TestCommand {
    uint32_t sequence;
    uint16_t client_id;
    uint8_t type;
    uint32_t payload_length;
};

/**
 * @test Test command queue operations
 *
 * Simulates writing commands to shared memory and reading them back.
 */
TEST_F(ShmInterfaceTest, CommandQueue_WriteRead) {
    shm_error_t err = shm_create(
        test_shm_name_,
        4096,
        (shm_permission_t)(SHM_PERM_READ | SHM_PERM_WRITE),
        (shm_flags_t)SHM_FLAG_CREATE,
        &handle_);
    ASSERT_EQ(err, SHM_OK);

    // Get pointer to shared memory
    void* shm_data = shm_get_data_ptr(handle_);
    ASSERT_NE(shm_data, nullptr);

    // Write command count at offset 0
    uint32_t* cmd_count = static_cast<uint32_t*>(shm_data);
    *cmd_count = 0;

    // Write command data after count
    TestCommand* commands = reinterpret_cast<TestCommand*>(
        static_cast<uint8_t*>(shm_data) + sizeof(uint32_t));

    // Write first command
    commands[0].sequence = 1;
    commands[0].client_id = 0x1001;
    commands[0].type = 0x01;  // REGISTER_SERVICE
    commands[0].payload_length = 0;

    // Increment count
    *cmd_count = 1;

    // Read back and verify
    EXPECT_EQ(*cmd_count, 1);
    EXPECT_EQ(commands[0].sequence, 1);
    EXPECT_EQ(commands[0].client_id, 0x1001);
    EXPECT_EQ(commands[0].type, 0x01);
}

/**
 * @test Test multiple commands in queue
 *
 * Verifies that multiple commands can be queued and read correctly.
 */
TEST_F(ShmInterfaceTest, CommandQueue_MultipleCommands) {
    shm_error_t err = shm_create(
        test_shm_name_,
        4096,
        (shm_permission_t)(SHM_PERM_READ | SHM_PERM_WRITE),
        (shm_flags_t)SHM_FLAG_CREATE,
        &handle_);
    ASSERT_EQ(err, SHM_OK);

    void* shm_data = shm_get_data_ptr(handle_);
    ASSERT_NE(shm_data, nullptr);

    // Layout: count (4) + commands (16 bytes each)
    uint32_t* cmd_count = static_cast<uint32_t*>(shm_data);
    *cmd_count = 0;

    TestCommand* commands = reinterpret_cast<TestCommand*>(
        static_cast<uint8_t*>(shm_data) + sizeof(uint32_t));

    // Write 3 commands
    for (int i = 0; i < 3; i++) {
        commands[i].sequence = i + 1;
        commands[i].client_id = 0x1000 + i;
        commands[i].type = 0x01 + i;  // REGISTER, UNREGISTER, FIND
        commands[i].payload_length = 0;
        (*cmd_count)++;
    }

    EXPECT_EQ(*cmd_count, 3);

    // Verify all commands
    for (int i = 0; i < 3; i++) {
        EXPECT_EQ(commands[i].sequence, i + 1);
        EXPECT_EQ(commands[i].client_id, 0x1000 + i);
    }
}

/**
 * @test Test notification triggers command processing
 *
 * Simulates the pattern where notification indicates new command is available.
 */
TEST_F(ShmInterfaceTest, NotifySignalsNewCommand) {
    shm_error_t err = shm_create(
        test_shm_name_,
        4096,
        (shm_permission_t)(SHM_PERM_READ | SHM_PERM_WRITE),
        (shm_flags_t)SHM_FLAG_CREATE,
        &handle_);
    ASSERT_EQ(err, SHM_OK);

    void* shm_data = shm_get_data_ptr(handle_);
    uint32_t* cmd_count = static_cast<uint32_t*>(shm_data);

    // Initially no commands
    EXPECT_EQ(*cmd_count, 0);

    // Write a command
    TestCommand* commands = reinterpret_cast<TestCommand*>(
        static_cast<uint8_t*>(shm_data) + sizeof(uint32_t));
    commands[0].sequence = 1;
    *cmd_count = 1;

    // Notify that new command is available
    err = shm_notify(handle_);
    ASSERT_EQ(err, SHM_OK);

    // Waiter receives notification
    err = shm_wait(handle_, 1000);
    EXPECT_EQ(err, SHM_OK);

    // Process command (read count)
    EXPECT_EQ(*cmd_count, 1);
}
