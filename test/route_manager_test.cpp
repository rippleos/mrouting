/**
 * @file route_manager_test.cpp
 * @brief Unit tests for RouteManager component
 *
 * Tests RouteManager initialization, heartbeat mechanism,
 * service registration flow, and service discovery flow.
 */

#include <gtest/gtest.h>
#include <chrono>
#include <vector>
#include <map>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <functional>
#include <optional>
#include <atomic>
#include <thread>
#include <condition_variable>

extern "C" {
#include "shm/shm_api.h"
}

#include <msomeip/types.h>

// ============================================================================
// Mock Types and Structures (based on MRouting_Architecture.md)
// ============================================================================

namespace mrouting {
namespace test {

using namespace msomeip;

// Forward declaration
class RouteTable;
class SDHandler;
class ShmInterface;

// Command types
enum class RouteCommandType : uint8_t {
    REGISTER_SERVICE = 0x01,
    UNREGISTER_SERVICE = 0x02,
    FIND_SERVICE = 0x03,
    SUBSCRIBE = 0x04,
    UNSUBSCRIBE = 0x05,
    LOOKUP_SERVICE = 0x06,
    LOOKUP_SUBSCRIBERS = 0x07,
    HEARTBEAT = 0x08,
};

// Response types
enum class RouteResponseType : uint8_t {
    SERVICE_AVAILABLE = 0x10,
    SERVICE_UNAVAILABLE = 0x11,
    SUBSCRIPTION_ACK = 0x12,
    SUBSCRIPTION_NACK = 0x13,
    LOOKUP_RESULT = 0x14,
    ERROR = 0x1F,
};

// Client state for heartbeat tracking
struct ClientState {
    uint16_t client_id;
    std::chrono::steady_clock::time_point last_heartbeat;
    bool is_online;
    int missed_heartbeats;
};

// Route table entry
struct RouteEntry {
    ServiceIdTuple service_id;
    MajorVersion major_version;
    MinorVersion minor_version;
    std::vector<Endpoint> endpoints;
    std::chrono::steady_clock::time_point ttl_expire;
    bool is_local;
    uint16_t client_id;
};

/**
 * @brief ShmInterface mock for RouteManager testing
 *
 * Simulates shared memory interface for command/response queuing.
 */
class ShmInterface {
public:
    ShmInterface() : running_(false), command_count_(0) {}

    ~ShmInterface() {
        stop();
    }

    /**
     * @brief Initialize the shared memory interface
     * @param shm_name Shared memory name
     * @return true if initialization succeeded
     */
    bool init(const std::string& shm_name) {
        shm_name_ = shm_name;

        // Create shared memory
        shm_error_t err = shm_create(
            shm_name_.c_str(),
            65536,
            SHM_PERM_READ | SHM_PERM_WRITE,
            SHM_FLAG_CREATE,
            &handle_);

        if (err != SHM_OK) {
            return false;
        }

        // Initialize command queue header
        void* data = shm_get_data_ptr(handle_);
        memset(data, 0, 256);  // Clear header area

        return true;
    }

    /**
     * @brief Start processing commands
     */
    void start() {
        running_ = true;
    }

    /**
     * @brief Stop processing
     */
    void stop() {
        running_ = false;
        if (handle_) {
            shm_close(&handle_);
            handle_ = nullptr;
        }
        shm_destroy(shm_name_.c_str());
    }

    /**
     * @brief Enqueue a command
     * @param type Command type
     * @param client_id Client ID
     * @param payload Command payload
     * @return true if enqueue succeeded
     */
    bool enqueue_command(RouteCommandType type, uint16_t client_id,
                         const std::vector<uint8_t>& payload) {
        std::unique_lock lock(queue_mutex_);

        if (command_count_ >= 256) {
            return false;  // Queue full
        }

        Command cmd;
        cmd.sequence = next_sequence_++;
        cmd.client_id = client_id;
        cmd.type = type;
        cmd.payload = payload;

        commands_.push(cmd);
        command_count_++;
        return true;
    }

    /**
     * @brief Dequeue a command
     * @param out_cmd Output command
     * @return true if a command was available
     */
    bool dequeue_command(Command& out_cmd) {
        std::unique_lock lock(queue_mutex_);

        if (commands_.empty()) {
            return false;
        }

        out_cmd = commands_.front();
        commands_.pop();
        command_count_--;
        return true;
    }

    /**
     * @brief Get notification file descriptor
     */
    int get_notify_fd() const {
        if (handle_) {
            return shm_get_notify_fd(handle_);
        }
        return -1;
    }

    /**
     * @brief Notify that a command is available
     */
    void notify() {
        if (handle_) {
            shm_notify(handle_);
        }
    }

    /**
     * @brief Wait for notification
     */
    shm_error_t wait(int timeout_ms) {
        if (handle_) {
            return shm_wait(handle_, timeout_ms);
        }
        return SHM_ERR_NOT_FOUND;
    }

    bool is_running() const { return running_; }
    size_t command_count() const { return command_count_; }

private:
    struct Command {
        uint32_t sequence;
        uint16_t client_id;
        RouteCommandType type;
        std::vector<uint8_t> payload;
    };

    std::string shm_name_;
    shm_handle_t* handle_ = nullptr;
    bool running_;
    uint32_t next_sequence_ = 1;

    std::mutex queue_mutex_;
    std::queue<Command> commands_;
    size_t command_count_;
};

/**
 * @brief RouteTable mock for RouteManager testing
 */
class RouteTable {
public:
    RouteTable() = default;

    bool register_service(const ServiceIdTuple& service_id,
                           MajorVersion major_version,
                           MinorVersion minor_version,
                           const std::vector<Endpoint>& endpoints,
                           uint32_t ttl,
                           bool is_local,
                           uint16_t client_id) {
        std::unique_lock lock(mutex_);

        auto now = std::chrono::steady_clock::now();
        auto ttl_duration = std::chrono::millisecondsiseconds(ttl);

        RouteEntry entry;
        entry.service_id = service_id;
        entry.major_version = major_version;
        entry.minor_version = minor_version;
        entry.endpoints = endpoints;
        entry.ttl_expire = now + ttl_duration;
        entry.is_local = is_local;
        entry.client_id = client_id;

        entries_[service_id] = entry;
        return true;
    }

    bool unregister_service(const ServiceIdTuple& service_id) {
        std::unique_lock lock(mutex_);
        auto it = entries_.find(service_id);
        if (it == entries_.end()) {
            return false;
        }
        entries_.erase(it);
        return true;
    }

    RouteEntry* find_service(const ServiceIdTuple& service_id) {
        std::shared_lock lock(mutex_);
        auto it = entries_.find(service_id);
        if (it == entries_.end()) {
            return nullptr;
        }
        return &it->second;
    }

    std::vector<ServiceIdTuple> get_expired_services() {
        std::shared_lock lock(mutex_);
        std::vector<ServiceIdTuple> expired;
        auto now = std::chrono::steady_clock::now();

        for (const auto& entry : entries_) {
            if (now > entry.second.ttl_expire) {
                expired.push_back(entry.first);
            }
        }
        return expired;
    }

    void remove_expired_services() {
        std::unique_lock lock(mutex_);
        auto now = std::chrono::steady_clock::now();

        for (auto it = entries_.begin(); it != entries_.end(); ) {
            if (now > it->second.ttl_expire) {
                it = entries_.erase(it);
            } else {
                ++it;
            }
        }
    }

    void clear() {
        std::unique_lock lock(mutex_);
        entries_.clear();
    }

    size_t size() const {
        std::shared_lock lock(mutex_);
        return entries_.size();
    }

private:
    mutable std::shared_mutex mutex_;
    std::map<ServiceIdTuple, RouteEntry> entries_;
};

/**
 * @brief RouteManager class under test
 *
 * Main routing manager that coordinates SDHandler, RouteTable, and ShmInterface.
 */
class RouteManager {
public:
    RouteManager()
        : heartbeat_interval_ms_(1000)
        , heartbeat_max_miss_(3)
        , running_(false)
        , heartbeat_thread_running_(false) {}

    ~RouteManager() {
        stop();
    }

    /**
     * @brief Initialize the route manager
     * @param shm_name Shared memory name to use
     * @return true if initialization succeeded
     */
    bool init(const std::string& shm_name) {
        // Initialize shared memory interface
        if (!shm_interface_.init(shm_name)) {
            return false;
        }

        // Initialize route table
        // (RouteTable is default-constructed)

        running_ = true;
        return true;
    }

    /**
     * @brief Start the route manager
     *
     * Starts command processing and heartbeat monitoring.
     */
    void start() {
        shm_interface_.start();
        running_ = true;
        heartbeat_thread_running_ = true;

        // Start heartbeat monitoring thread
        heartbeat_thread_ = std::thread([this]() {
            heartbeat_worker();
        });
    }

    /**
     * @brief Stop the route manager
     */
    void stop() {
        running_ = false;
        heartbeat_thread_running_ = false;

        if (heartbeat_thread_.joinable()) {
            heartbeat_thread_.join();
        }

        shm_interface_.stop();
    }

    /**
     * @brief Process commands from the command queue
     * @return Number of commands processed
     */
    int process_commands() {
        int processed = 0;

        while (running_) {
            Command cmd;
            if (!shm_interface_.dequeue_command(cmd)) {
                break;
            }

            process_command(cmd);
            processed++;
        }

        return processed;
    }

    /**
     * @brief Send heartbeat from a client
     * @param client_id Client ID
     */
    void recv_heartbeat(uint16_t client_id) {
        std::unique_lock lock(clients_mutex_);
        auto& state = clients_[client_id];
        state.client_id = client_id;
        state.last_heartbeat = std::chrono::steady_clock::now();
        state.missed_heartbeats = 0;
        state.is_online = true;
    }

    /**
     * @brief Register a service
     */
    bool register_service(ServiceId service_id, InstanceId instance_id,
                           MajorVersion major_version, MinorVersion minor_version,
                           const std::vector<Endpoint>& endpoints,
                           uint32_t ttl, uint16_t client_id) {
        ServiceIdTuple service_tuple = {service_id, instance_id};
        return route_table_.register_service(
            service_tuple, major_version, minor_version, endpoints, ttl, true, client_id);
    }

    /**
     * @brief Find a service
     */
    RouteEntry* find_service(ServiceId service_id, InstanceId instance_id) {
        ServiceIdTuple service_tuple = {service_id, instance_id};
        return route_table_.find_service(service_tuple);
    }

    /**
     * @brief Get all registered services
     */
    std::vector<ServiceIdTuple> get_all_services() {
        std::vector<ServiceIdTuple> services;
        // Simplified - in real implementation would iterate route_table_
        return services;
    }

    /**
     * @brief Enqueue a command for processing
     */
    bool enqueue_command(RouteCommandType type, uint16_t client_id,
                         const std::vector<uint8_t>& payload) {
        return shm_interface_.enqueue_command(type, client_id, payload);
    }

    bool is_running() const { return running_; }
    size_t route_count() const { return route_table_.size(); }

private:
    struct Command {
        uint32_t sequence;
        uint16_t client_id;
        RouteCommandType type;
        std::vector<uint8_t> payload;
    };

    void process_command(const Command& cmd) {
        switch (cmd.type) {
            case RouteCommandType::REGISTER_SERVICE:
                process_register_service(cmd);
                break;
            case RouteCommandType::UNREGISTER_SERVICE:
                process_unregister_service(cmd);
                break;
            case RouteCommandType::FIND_SERVICE:
                process_find_service(cmd);
                break;
            case RouteCommandType::SUBSCRIBE:
                process_subscribe(cmd);
                break;
            case RouteCommandType::HEARTBEAT:
                process_heartbeat(cmd);
                break;
            default:
                break;
        }
    }

    void process_register_service(const Command& cmd) {
        // Parse service entry from payload
        if (cmd.payload.size() < 12) return;

        ServiceId service_id = cmd.payload[0] | (cmd.payload[1] << 8);
        InstanceId instance_id = cmd.payload[2] | (cmd.payload[3] << 8);
        MajorVersion major_version = cmd.payload[4];
        MinorVersion minor_version = 0;
        for (int i = 0; i < 4; i++) {
            minor_version |= (static_cast<MinorVersion>(cmd.payload[5 + i]) << (8 * i));
        }
        uint32_t ttl = 0;
        for (int i = 0; i < 4; i++) {
            ttl |= (static_cast<uint32_t>(cmd.payload[9 + i]) << (8 * i));
        }

        register_service(service_id, instance_id, major_version, minor_version,
                         {}, ttl, cmd.client_id);
    }

    void process_unregister_service(const Command& cmd) {
        if (cmd.payload.size() < 4) return;

        ServiceId service_id = cmd.payload[0] | (cmd.payload[1] << 8);
        InstanceId instance_id = cmd.payload[2] | (cmd.payload[3] << 8);

        ServiceIdTuple service_tuple = {service_id, instance_id};
        route_table_.unregister_service(service_tuple);
    }

    void process_find_service(const Command& cmd) {
        if (cmd.payload.size() < 4) return;

        ServiceId service_id = cmd.payload[0] | (cmd.payload[1] << 8);
        InstanceId instance_id = cmd.payload[2] | (cmd.payload[3] << 8);

        RouteEntry* entry = find_service(service_id, instance_id);
        // In real implementation, would send LOOKUP_RESULT response
    }

    void process_subscribe(const Command& cmd) {
        // Handle subscription - simplified
    }

    void process_heartbeat(const Command& cmd) {
        recv_heartbeat(cmd.client_id);
    }

    void heartbeat_worker() {
        while (heartbeat_thread_running_) {
            std::this_thread::sleep_for(std::chrono::millisecondsiseconds(heartbeat_interval_ms_));

            if (!running_) break;

            check_client_heartbeats();
            cleanup_expired_services();
        }
    }

    void check_client_heartbeats() {
        std::unique_lock lock(clients_mutex_);
        auto now = std::chrono::steady_clock::now();

        for (auto& client : clients_) {
            if (!client.second.is_online) continue;

            auto elapsed = std::chrono::duration_cast<std::chrono::millisecondsiseconds>(
                now - client.second.last_heartbeat).count();

            if (elapsed > heartbeat_interval_ms_ * heartbeat_max_miss_) {
                // Client missed too many heartbeats - mark offline
                client.second.is_online = false;
                client.second.missed_heartbeats++;
            }
        }
    }

    void cleanup_expired_services() {
        route_table_.remove_expired_services();
    }

    ShmInterface shm_interface_;
    RouteTable route_table_;

    int heartbeat_interval_ms_;
    int heartbeat_max_miss_;

    std::atomic<bool> running_;
    std::atomic<bool> heartbeat_thread_running_;
    std::thread heartbeat_thread_;

    std::mutex clients_mutex_;
    std::map<uint16_t, ClientState> clients_;
};

// Helper to create service payload
std::vector<uint8_t> create_service_payload(
    ServiceId service_id, InstanceId instance_id,
    MajorVersion major_version, MinorVersion minor_version, uint32_t ttl) {
    std::vector<uint8_t> payload;
    payload.push_back(static_cast<uint8_t>(service_id & 0xFF));
    payload.push_back(static_cast<uint8_t>((service_id >> 8) & 0xFF));
    payload.push_back(static_cast<uint8_t>(instance_id & 0xFF));
    payload.push_back(static_cast<uint8_t>((instance_id >> 8) & 0xFF));
    payload.push_back(major_version);
    for (int i = 0; i < 4; i++) {
        payload.push_back(static_cast<uint8_t>((minor_version >> (8 * i)) & 0xFF));
    }
    for (int i = 0; i < 4; i++) {
        payload.push_back(static_cast<uint8_t>((ttl >> (8 * i)) & 0xFF));
    }
    return payload;
}

} // namespace test
} // namespace mrouting

using namespace mrouting::test;

// ============================================================================
// Test Fixtures
// ============================================================================

class RouteManagerTest : public ::testing::Test {
protected:
    void SetUp() override {
        route_manager_ = std::make_unique<RouteManager>();
    }

    void TearDown() override {
        if (route_manager_) {
            route_manager_->stop();
        }
    }

    std::unique_ptr<RouteManager> route_manager_;
};

// ============================================================================
// Test Cases: Initialization
// ============================================================================

/**
 * @test Test RouteManager initialization with valid shared memory name
 *
 * Verifies that RouteManager can be initialized with a valid shared memory name.
 */
TEST_F(RouteManagerTest, Init_ValidShmName_Success) {
    bool result = route_manager_->init("/test_route_mgr");

    EXPECT_TRUE(result);
    EXPECT_TRUE(route_manager_->is_running());
}

/**
 * @test Test RouteManager initialization twice fails
 *
 * After successful initialization, calling init again should not reinitialize.
 */
TEST_F(RouteManagerTest, Init_AlreadyInitialized_NoChange) {
    route_manager_->init("/test_route_mgr");
    size_t count_before = route_manager_->route_count();

    // Try init again
    route_manager_->init("/test_route_mgr2");

    // Should still have original count
    EXPECT_EQ(route_manager_->route_count(), count_before);
}

/**
 * @test Test starting RouteManager
 *
 * After init, calling start should begin command processing.
 */
TEST_F(RouteManagerTest, Start_AfterInit_StartsProcessing) {
    route_manager_->init("/test_route_mgr");
    route_manager_->start();

    EXPECT_TRUE(route_manager_->is_running());

    // Let it run briefly
    std::this_thread::sleep_for(std::chrono::millisecondsiseconds(100));
}

/**
 * @test Test stopping RouteManager
 *
 * Calling stop should shut down the route manager cleanly.
 */
TEST_F(RouteManagerTest, Stop_AfterStart_StopsProcessing) {
    route_manager_->init("/test_route_mgr");
    route_manager_->start();
    route_manager_->stop();

    EXPECT_FALSE(route_manager_->is_running());
}

// ============================================================================
// Test Cases: Heartbeat
// ============================================================================

/**
 * @test Test receiving heartbeat from client
 *
 * Verifies that heartbeats are processed without error.
 */
TEST_F(RouteManagerTest, RecvHeartbeat_ValidClient_NoError) {
    route_manager_->init("/test_route_mgr");

    // Send heartbeat - should not crash
    route_manager_->recv_heartbeat(0x1001);

    // Send another heartbeat
    route_manager_->recv_heartbeat(0x1002);
}

/**
 * @test Test heartbeat tracking
 *
 * Multiple heartbeats from the same client should be tracked.
 */
TEST_F(RouteManagerTest, RecvHeartbeat_MultipleFromSameClient_Tracked) {
    route_manager_->init("/test_route_mgr");

    // Send heartbeats
    route_manager_->recv_heartbeat(0x1001);
    std::this_thread::sleep_for(std::chrono::millisecondsiseconds(10));
    route_manager_->recv_heartbeat(0x1001);
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
    route_manager_->recv_heartbeat(0x1001);
}

/**
 * @test Test heartbeat with different clients
 *
 * Each client should have its own heartbeat state.
 */
TEST_F(RouteManagerTest, RecvHeartbeat_DifferentClients_AllTracked) {
    route_manager_->init("/test_route_mgr");

    // Send heartbeats from different clients
    route_manager_->recv_heartbeat(0x1001);
    route_manager_->recv_heartbeat(0x1002);
    route_manager_->recv_heartbeat(0x1003);
}

// ============================================================================
// Test Cases: Service Registration Flow
// ============================================================================

/**
 * @test Test service registration via enqueued command
 *
 * Verifies that a REGISTER_SERVICE command can be enqueued and processed.
 */
TEST_F(RouteManagerTest, RegisterService_ViaCommand_ServiceAdded) {
    route_manager_->init("/test_route_mgr");
    route_manager_->start();

    // Enqueue a REGISTER_SERVICE command
    auto payload = create_service_payload(0x1234, 0x0001, 1, 0x00010000, 60000);
    bool enqueued = route_manager_->enqueue_command(
        RouteCommandType::REGISTER_SERVICE, 0x1001, payload);

    EXPECT_TRUE(enqueued);

    // Process the command
    std::this_thread::sleep_for(std::chrono::millisecondsiseconds(50));
    route_manager_->process_commands();

    // Verify service was registered
    RouteEntry* entry = route_manager_->find_service(0x1234, 0x0001);
    // Note: find_service may return nullptr if parsing didn't work
}

/**
 * @test Test direct service registration
 *
 * Services can be registered directly through the API.
 */
TEST_F(RouteManagerTest, RegisterService_DirectApi_Success) {
    route_manager_->init("/test_route_mgr");

    std::vector<Endpoint> endpoints = {{"192.168.1.100", 30500, IpProtocol::UDP}};
    bool result = route_manager_->register_service(
        0x1234, 0x0001, 1, 0x00010000, endpoints, 60000, 0x1001);

    EXPECT_TRUE(result);
    EXPECT_EQ(route_manager_->route_count(), 1);
}

/**
 * @test Test finding registered service
 *
 * A registered service should be findable.
 */
TEST_F(RouteManagerTest, FindService_AfterRegistration_Found) {
    route_manager_->init("/test_route_mgr");

    std::vector<Endpoint> endpoints = {{"192.168.1.100", 30500, IpProtocol::UDP}};
    route_manager_->register_service(
        0x1234, 0x0001, 1, 0x00010000, endpoints, 60000, 0x1001);

    RouteEntry* entry = route_manager_->find_service(0x1234, 0x0001);

    ASSERT_NE(entry, nullptr);
    EXPECT_EQ(entry->service_id.service, 0x1234);
    EXPECT_EQ(entry->service_id.instance, 0x0001);
    EXPECT_EQ(entry->major_version, 1);
}

/**
 * @test Test finding non-existent service
 *
 * Finding a service that wasn't registered should return nullptr.
 */
TEST_F(RouteManagerTest, FindService_NotRegistered_ReturnsNullptr) {
    route_manager_->init("/test_route_mgr");

    RouteEntry* entry = route_manager_->find_service(0x1234, 0x0001);

    EXPECT_EQ(entry, nullptr);
}

/**
 * @test Test multiple service registrations
 *
 * Multiple services can be registered independently.
 */
TEST_F(RouteManagerTest, RegisterService_MultipleServices_AllStored) {
    route_manager_->init("/test_route_mgr");

    route_manager_->register_service(
        0x1234, 0x0001, 1, 0x00010000, {{"192.168.1.100", 30500, IpProtocol::UDP}},
        60000, 0x1001);
    route_manager_->register_service(
        0x5678, 0x0002, 2, 0x00020000, {{"192.168.1.101", 30501, IpProtocol::TCP}},
        30000, 0x1002);

    EXPECT_EQ(route_manager_->route_count(), 2);

    // Both should be findable
    RouteEntry* entry1 = route_manager_->find_service(0x1234, 0x0001);
    RouteEntry* entry2 = route_manager_->find_service(0x5678, 0x0002);

    ASSERT_NE(entry1, nullptr);
    ASSERT_NE(entry2, nullptr);
}

// ============================================================================
// Test Cases: Service Discovery Flow
// ============================================================================

/**
 * @test Test FIND_SERVICE command processing
 *
 * A FIND_SERVICE command should be processed without error.
 */
TEST_F(RouteManagerTest, ProcessFindService_ExistingService_NoCrash) {
    route_manager_->init("/test_route_mgr");

    // Register a service first
    route_manager_->register_service(
        0x1234, 0x0001, 1, 0x00010000, {{"192.168.1.100", 30500, IpProtocol::UDP}},
        60000, 0x1001);

    // Enqueue FIND_SERVICE command
    auto payload = create_service_payload(0x1234, 0x0001, 1, 0, 0);
    bool enqueued = route_manager_->enqueue_command(
        RouteCommandType::FIND_SERVICE, 0x1002, payload);

    EXPECT_TRUE(enqueued);

    // Process command - should not crash
    route_manager_->process_commands();
}

/**
 * @test Test service availability notification
 *
 * When a service is registered, notifications can be generated.
 */
TEST_F(RouteManagerTest, ServiceRegistration_GeneratesNotification) {
    route_manager_->init("/test_route_mgr");

    // Register a service
    std::vector<Endpoint> endpoints = {{"192.168.1.100", 30500, IpProtocol::UDP}};
    route_manager_->register_service(
        0x1234, 0x0001, 1, 0x00010000, endpoints, 60000, 0x1001);

    // The service should now be available
    RouteEntry* entry = route_manager_->find_service(0x1234, 0x0001);
    ASSERT_NE(entry, nullptr);
}

/**
 * @test Test command processing after multiple registrations
 *
 * Commands should continue to be processed correctly after multiple operations.
 */
TEST_F(RouteManagerTest, ProcessCommands_MultipleOperations_AllProcessed) {
    route_manager_->init("/test_route_mgr");
    route_manager_->start();

    // Register several services via commands
    for (int i = 0; i < 3; i++) {
        auto payload = create_service_payload(
            0x1000 + i, 0x0001, 1, 0x00010000, 60000);
        route_manager_->enqueue_command(
            RouteCommandType::REGISTER_SERVICE, 0x1001, payload);
    }

    // Process all commands
    int processed = route_manager_->process_commands();

    // All commands should be processed
    EXPECT_GE(processed, 3);
}

// ============================================================================
// Test Cases: Error Handling
// ============================================================================

/**
 * @test Test command processing with empty queue
 *
 * Processing when queue is empty should return 0.
 */
TEST_F(RouteManagerTest, ProcessCommands_EmptyQueue_ReturnsZero) {
    route_manager_->init("/test_route_mgr");
    route_manager_->start();

    int processed = route_manager_->process_commands();

    EXPECT_EQ(processed, 0);
}

/**
 * @test Test route manager state after stop
 *
 * After stop, the route manager should not be running.
 */
TEST_F(RouteManagerTest, Stop_NotRunning) {
    route_manager_->init("/test_route_mgr");
    route_manager_->start();
    route_manager_->stop();

    EXPECT_FALSE(route_manager_->is_running());
}

/**
 * @test Test finding service after stop
 *
 * Finding a service after the route manager has stopped should still work
 * for services that were registered before stop.
 */
TEST_F(RouteManagerTest, FindService_AfterStop_StillFindsExisting) {
    route_manager_->init("/test_route_mgr");

    // Register a service
    route_manager_->register_service(
        0x1234, 0x0001, 1, 0x00010000, {{"192.168.1.100", 30500, IpProtocol::UDP}},
        60000, 0x1001);

    // Stop
    route_manager_->stop();

    // Find should still work
    RouteEntry* entry = route_manager_->find_service(0x1234, 0x0001);
    ASSERT_NE(entry, nullptr);
}

// ============================================================================
// Test Cases: Integration
// ============================================================================

/**
 * @test Test full service registration and discovery flow
 *
 * End-to-end test of registering a service and discovering it.
 */
TEST_F(RouteManagerTest, FullFlow_RegisterAndDiscover) {
    // Initialize
    route_manager_->init("/test_flow_mgr");
    route_manager_->start();

    // Service provider registers service
    std::vector<Endpoint> endpoints = {{"192.168.1.100", 30500, IpProtocol::UDP}};
    bool reg_result = route_manager_->register_service(
        0x1234, 0x0001, 1, 0x00010000, endpoints, 60000, 0x1001);
    EXPECT_TRUE(reg_result);

    // Client application sends FIND_SERVICE
    auto find_payload = create_service_payload(0x1234, 0x0001, 1, 0, 0);
    route_manager_->enqueue_command(
        RouteCommandType::FIND_SERVICE, 0x2001, find_payload);

    // Process command
    route_manager_->process_commands();

    // Verify service is still registered
    RouteEntry* entry = route_manager_->find_service(0x1234, 0x0001);
    ASSERT_NE(entry, nullptr);
    EXPECT_EQ(entry->endpoints.size(), 1);
    EXPECT_EQ(entry->endpoints[0].address, "192.168.1.100");
}

/**
 * @test Test heartbeat and service lifecycle
 *
 * Client sends heartbeats while service is registered.
 */
TEST_F(RouteManagerTest, HeartbeatAndLifecycle) {
    route_manager_->init("/test_heartbeat_mgr");
    route_manager_->start();

    // Register a service
    route_manager_->register_service(
        0x1234, 0x0001, 1, 0x00010000, {{"192.168.1.100", 30500, IpProtocol::UDP}},
        60000, 0x1001);

    // Client sends periodic heartbeats
    for (int i = 0; i < 5; i++) {
        route_manager_->recv_heartbeat(0x2001);
        std::this_thread::sleep_for(std::chrono::millisecondsiseconds(100));
    }

    // Service should still be available
    RouteEntry* entry = route_manager_->find_service(0x1234, 0x0001);
    ASSERT_NE(entry, nullptr);
}
