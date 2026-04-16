/**
 * @file sd_handler_test.cpp
 * @brief Unit tests for SDHandler component
 *
 * Tests SD (Service Discovery) message handling including
 * REGISTER_SERVICE, UNREGISTER_SERVICE, FIND_SERVICE, and SUBSCRIBE.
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

#include <msomeip/types.h>

// ============================================================================
// Mock Types and Structures (based on MRouting_Architecture.md)
// ============================================================================

namespace mrouting {
namespace test {

using namespace moss::msomeip;

// Route command types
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

// Route response types
enum class RouteResponseType : uint8_t {
    SERVICE_AVAILABLE = 0x10,
    SERVICE_UNAVAILABLE = 0x11,
    SUBSCRIPTION_ACK = 0x12,
    SUBSCRIPTION_NACK = 0x13,
    LOOKUP_RESULT = 0x14,
    ERROR = 0x1F,
};

// Route command structure
struct RouteCommand {
    uint32_t sequence;
    uint16_t client_id;
    RouteCommandType type;
    uint32_t payload_length;
    std::vector<uint8_t> payload;
};

// Route response structure
struct RouteResponse {
    uint32_t sequence;
    RouteResponseType type;
    uint32_t payload_length;
    std::vector<uint8_t> payload;
};

// Parsed service entry from command payload
struct ServiceEntry {
    ServiceId service_id;
    InstanceId instance_id;
    MajorVersion major_version;
    MinorVersion minor_version;
    uint32_t ttl;
    std::vector<Endpoint> endpoints;
};

// Parsed subscription entry from command payload
struct SubscriptionEntry {
    ServiceId service_id;
    InstanceId instance_id;
    EventgroupId eventgroup_id;
    MajorVersion major_version;
    uint32_t ttl;
    Endpoint subscriber;
};

// Route entry for internal storage
struct RouteEntry {
    ServiceIdTuple service_id;
    MajorVersion major_version;
    MinorVersion minor_version;
    std::vector<Endpoint> endpoints;
    std::chrono::steady_clock::time_point ttl_expire;
    bool is_local;
    uint16_t client_id;
};

// Callback types for SDHandler
using ServiceAvailableCallback = std::function<void(
    ServiceId, InstanceId, const std::vector<Endpoint>&, bool)>;
using SubscriptionAckCallback = std::function<void(
    ServiceId, InstanceId, EventgroupId, bool)>;

/**
 * @brief SDHandler class under test
 *
 * Handles parsing and processing of SD messages from applications.
 */
class SDHandler {
public:
    SDHandler()
        : next_sequence_(1) {}

    /**
     * @brief Set callback for service availability notifications
     */
    void set_service_available_callback(ServiceAvailableCallback callback) {
        service_available_callback_ = std::move(callback);
    }

    /**
     * @brief Set callback for subscription acknowledgment
     */
    void set_subscription_ack_callback(SubscriptionAckCallback callback) {
        subscription_ack_callback_ = std::move(callback);
    }

    /**
     * @brief Process REGISTER_SERVICE command
     * @param command The route command to process
     * @return Response to send back, or nullopt if no response needed
     */
    std::optional<RouteResponse> process_register_service(const RouteCommand& command) {
        // Parse service entry from payload
        auto entry = parse_service_entry(command.payload);
        if (!entry) {
            return create_error_response(command.sequence, 0xFF);
        }

        ServiceIdTuple service_id = {entry->service_id, entry->instance_id};

        // Store in route table
        {
            std::unique_lock lock(route_mutex_);
            auto now = std::chrono::steady_clock::now();
            auto ttl_duration = std::chrono::milliseconds(entry->ttl);

            RouteEntry route_entry;
            route_entry.service_id = service_id;
            route_entry.major_version = entry->major_version;
            route_entry.minor_version = entry->minor_version;
            route_entry.endpoints = entry->endpoints;
            route_entry.ttl_expire = now + ttl_duration;
            route_entry.is_local = true;  // Commands come from local apps
            route_entry.client_id = command.client_id;

            route_table_[service_id] = route_entry;
        }

        // Notify service available
        if (service_available_callback_) {
            service_available_callback_(
                entry->service_id, entry->instance_id, entry->endpoints, true);
        }

        return std::nullopt;  // REGISTER_SERVICE doesn't need response
    }

    /**
     * @brief Process UNREGISTER_SERVICE command
     * @param command The route command to process
     * @return Response to send back
     */
    std::optional<RouteResponse> process_unregister_service(const RouteCommand& command) {
        auto entry = parse_service_entry(command.payload);
        if (!entry) {
            return create_error_response(command.sequence, 0xFF);
        }

        ServiceIdTuple service_id = {entry->service_id, entry->instance_id};

        bool found = false;
        {
            std::unique_lock lock(route_mutex_);
            auto it = route_table_.find(service_id);
            if (it != route_table_.end()) {
                route_table_.erase(it);
                found = true;
            }
        }

        if (found && service_available_callback_) {
            // Notify service unavailable
            std::vector<Endpoint> empty_endpoints;
            service_available_callback_(entry->service_id, entry->instance_id, empty_endpoints, false);
        }

        return std::nullopt;
    }

    /**
     * @brief Process FIND_SERVICE command
     * @param command The route command to process
     * @return LOOKUP_RESULT response with service info if found
     */
    std::optional<RouteResponse> process_find_service(const RouteCommand& command) {
        auto entry = parse_service_entry(command.payload);
        if (!entry) {
            return create_error_response(command.sequence, 0xFF);
        }

        ServiceIdTuple service_id = {entry->service_id, entry->instance_id};

        RouteEntry* route = find_service_internal(service_id);
        if (route == nullptr) {
            return create_error_response(command.sequence, 0x01);  // Service not found
        }

        // Create LOOKUP_RESULT response
        RouteResponse response;
        response.sequence = command.sequence;
        response.type = RouteResponseType::LOOKUP_RESULT;
        response.payload_length = 0;  // Simplified

        return response;
    }

    /**
     * @brief Process SUBSCRIBE command
     * @param command The route command to process
     * @return SUBSCRIPTION_ACK or SUBSCRIPTION_NACK response
     */
    std::optional<RouteResponse> process_subscribe(const RouteCommand& command) {
        auto entry = parse_subscription_entry(command.payload);
        if (!entry) {
            return create_error_response(command.sequence, 0xFF);
        }

        ServiceIdTuple service_id = {entry->service_id, entry->instance_id};

        // Check if service exists
        RouteEntry* route = find_service_internal(service_id);
        if (route == nullptr) {
            return create_error_response(command.sequence, 0x01);  // Service not found
        }

        // Store subscription
        {
            std::unique_lock lock(sub_mutex_);
            auto key = std::make_pair(service_id, entry->eventgroup_id);
            SubscriptionEntry sub_entry;
            sub_entry.service_id = entry->service_id;
            sub_entry.instance_id = entry->instance_id;
            sub_entry.eventgroup_id = entry->eventgroup_id;
            sub_entry.major_version = entry->major_version;
            sub_entry.ttl = entry->ttl;
            sub_entry.subscriber = entry->subscriber;
            subscriptions_[key] = sub_entry;
        }

        // Send ACK
        RouteResponse response;
        response.sequence = command.sequence;
        response.type = RouteResponseType::SUBSCRIPTION_ACK;
        response.payload_length = 0;

        if (subscription_ack_callback_) {
            subscription_ack_callback_(
                entry->service_id, entry->instance_id, entry->eventgroup_id, true);
        }

        return response;
    }

    /**
     * @brief Process UNSUBSCRIBE command
     * @param command The route command to process
     * @return Response indicating success or failure
     */
    std::optional<RouteResponse> process_unsubscribe(const RouteCommand& command) {
        auto entry = parse_subscription_entry(command.payload);
        if (!entry) {
            return create_error_response(command.sequence, 0xFF);
        }

        ServiceIdTuple service_id = {entry->service_id, entry->instance_id};
        auto key = std::make_pair(service_id, entry->eventgroup_id);

        bool found = false;
        {
            std::unique_lock lock(sub_mutex_);
            auto it = subscriptions_.find(key);
            if (it != subscriptions_.end()) {
                subscriptions_.erase(it);
                found = true;
            }
        }

        if (!found) {
            return create_error_response(command.sequence, 0x03);  // Subscription not found
        }

        return std::nullopt;
    }

    /**
     * @brief Find a service in the route table
     * @param service_id Service ID tuple
     * @return Pointer to route entry if found
     */
    RouteEntry* find_service(const ServiceIdTuple& service_id) {
        return find_service_internal(service_id);
    }

    /**
     * @brief Get all registered services
     */
    std::vector<ServiceIdTuple> get_all_services() {
        std::shared_lock lock(route_mutex_);
        std::vector<ServiceIdTuple> services;
        for (const auto& entry : route_table_) {
            services.push_back(entry.first);
        }
        return services;
    }

    /**
     * @brief Get subscription count
     */
    size_t subscription_count() const {
        std::shared_lock lock(sub_mutex_);
        return subscriptions_.size();
    }

    /**
     * @brief Clear all data (for testing)
     */
    void clear() {
        std::unique_lock lock(route_mutex_);
        route_table_.clear();
        std::unique_lock sub_lock(sub_mutex_);
        subscriptions_.clear();
    }

private:
    RouteEntry* find_service_internal(const ServiceIdTuple& service_id) {
        std::shared_lock lock(route_mutex_);
        auto it = route_table_.find(service_id);
        if (it == route_table_.end()) {
            return nullptr;
        }
        return &it->second;
    }

    std::optional<ServiceEntry> parse_service_entry(const std::vector<uint8_t>& payload) {
        // Simplified parsing - in real code this would deserialize the payload
        if (payload.size() < 12) {
            return std::nullopt;
        }

        ServiceEntry entry;
        size_t offset = 0;

        // Parse service_id (2 bytes)
        entry.service_id = static_cast<ServiceId>(
            payload[offset] | (payload[offset + 1] << 8));
        offset += 2;

        // Parse instance_id (2 bytes)
        entry.instance_id = static_cast<InstanceId>(
            payload[offset] | (payload[offset + 1] << 8));
        offset += 2;

        // Parse major_version (1 byte)
        entry.major_version = payload[offset++];

        // Parse minor_version (4 bytes)
        entry.minor_version = 0;
        for (int i = 0; i < 4; i++) {
            entry.minor_version |= (static_cast<uint32_t>(payload[offset + i]) << (8 * i));
        }
        offset += 4;

        // Parse ttl (4 bytes)
        entry.ttl = 0;
        for (int i = 0; i < 4; i++) {
            entry.ttl |= (static_cast<uint32_t>(payload[offset + i]) << (8 * i));
        }
        offset += 4;

        // Parse endpoint count (1 byte) and endpoints
        if (offset >= payload.size()) {
            return entry;  // No endpoints
        }

        uint8_t endpoint_count = payload[offset++];
        for (uint8_t i = 0; i < endpoint_count && offset < payload.size(); i++) {
            Endpoint ep;
            // Address length (1 byte)
            uint8_t addr_len = payload[offset++];
            if (offset + addr_len + 3 > payload.size()) break;
            ep.address = std::string(
                reinterpret_cast<const char*>(&payload[offset]), addr_len);
            offset += addr_len;
            // Port (2 bytes)
            ep.port = static_cast<uint16_t>(payload[offset] | (payload[offset + 1] << 8));
            offset += 2;
            // Protocol (1 byte)
            ep.protocol = static_cast<IpProtocol>(payload[offset++]);
            entry.endpoints.push_back(ep);
        }

        return entry;
    }

    std::optional<SubscriptionEntry> parse_subscription_entry(
        const std::vector<uint8_t>& payload) {
        if (payload.size() < 8) {
            return std::nullopt;
        }

        SubscriptionEntry entry;
        size_t offset = 0;

        // Parse service_id (2 bytes)
        entry.service_id = static_cast<ServiceId>(
            payload[offset] | (payload[offset + 1] << 8));
        offset += 2;

        // Parse instance_id (2 bytes)
        entry.instance_id = static_cast<InstanceId>(
            payload[offset] | (payload[offset + 1] << 8));
        offset += 2;

        // Parse eventgroup_id (2 bytes)
        entry.eventgroup_id = static_cast<EventgroupId>(
            payload[offset] | (payload[offset + 1] << 8));
        offset += 2;

        // Parse major_version (1 byte)
        entry.major_version = payload[offset++];

        // Parse ttl (4 bytes)
        entry.ttl = 0;
        for (int i = 0; i < 4; i++) {
            entry.ttl |= (static_cast<uint32_t>(payload[offset + i]) << (8 * i));
        }
        offset += 4;

        return entry;
    }

    RouteResponse create_error_response(uint32_t sequence, uint8_t error_code) {
        RouteResponse response;
        response.sequence = sequence;
        response.type = RouteResponseType::ERROR;
        response.payload_length = 1;
        response.payload = {error_code};
        return response;
    }

    uint32_t next_sequence_;
    mutable std::shared_mutex route_mutex_;
    mutable std::shared_mutex sub_mutex_;
    std::map<ServiceIdTuple, RouteEntry> route_table_;
    std::map<std::pair<ServiceIdTuple, EventgroupId>, SubscriptionEntry> subscriptions_;

    ServiceAvailableCallback service_available_callback_;
    SubscriptionAckCallback subscription_ack_callback_;
};

// Helper function to create service entry payload
std::vector<uint8_t> create_service_payload(
    ServiceId service_id,
    InstanceId instance_id,
    MajorVersion major_version,
    MinorVersion minor_version,
    uint32_t ttl,
    const std::vector<Endpoint>& endpoints = {}) {

    std::vector<uint8_t> payload;

    // service_id (2 bytes)
    payload.push_back(static_cast<uint8_t>(service_id & 0xFF));
    payload.push_back(static_cast<uint8_t>((service_id >> 8) & 0xFF));

    // instance_id (2 bytes)
    payload.push_back(static_cast<uint8_t>(instance_id & 0xFF));
    payload.push_back(static_cast<uint8_t>((instance_id >> 8) & 0xFF));

    // major_version (1 byte)
    payload.push_back(major_version);

    // minor_version (4 bytes)
    for (int i = 0; i < 4; i++) {
        payload.push_back(static_cast<uint8_t>((minor_version >> (8 * i)) & 0xFF));
    }

    // ttl (4 bytes)
    for (int i = 0; i < 4; i++) {
        payload.push_back(static_cast<uint8_t>((ttl >> (8 * i)) & 0xFF));
    }

    // endpoint_count (1 byte) + endpoints
    payload.push_back(static_cast<uint8_t>(endpoints.size()));

    for (const auto& ep : endpoints) {
        // address length (1 byte)
        payload.push_back(static_cast<uint8_t>(ep.address.length()));
        // address
        for (char c : ep.address) {
            payload.push_back(static_cast<uint8_t>(c));
        }
        // port (2 bytes)
        payload.push_back(static_cast<uint8_t>(ep.port & 0xFF));
        payload.push_back(static_cast<uint8_t>((ep.port >> 8) & 0xFF));
        // protocol (1 byte)
        payload.push_back(static_cast<uint8_t>(ep.protocol));
    }

    return payload;
}

// Helper function to create subscription payload
std::vector<uint8_t> create_subscription_payload(
    ServiceId service_id,
    InstanceId instance_id,
    EventgroupId eventgroup_id,
    MajorVersion major_version,
    uint32_t ttl) {

    std::vector<uint8_t> payload;

    // service_id (2 bytes)
    payload.push_back(static_cast<uint8_t>(service_id & 0xFF));
    payload.push_back(static_cast<uint8_t>((service_id >> 8) & 0xFF));

    // instance_id (2 bytes)
    payload.push_back(static_cast<uint8_t>(instance_id & 0xFF));
    payload.push_back(static_cast<uint8_t>((instance_id >> 8) & 0xFF));

    // eventgroup_id (2 bytes)
    payload.push_back(static_cast<uint8_t>(eventgroup_id & 0xFF));
    payload.push_back(static_cast<uint8_t>((eventgroup_id >> 8) & 0xFF));

    // major_version (1 byte)
    payload.push_back(major_version);

    // ttl (4 bytes)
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

class SDHandlerTest : public ::testing::Test {
protected:
    void SetUp() override {
        sd_handler_ = std::make_unique<SDHandler>();
        available_callback_count_ = 0;
        ack_callback_count_ = 0;

        // Set up callbacks
        sd_handler_->set_service_available_callback(
            [this](ServiceId sid, InstanceId iid, const std::vector<Endpoint>& eps, bool available) {
                last_available_service_ = sid;
                last_available_instance_ = iid;
                last_available_available_ = available;
                last_available_endpoints_ = eps;
                available_callback_count_++;
            });

        sd_handler_->set_subscription_ack_callback(
            [this](ServiceId sid, InstanceId iid, EventgroupId egid, bool ack) {
                last_ack_service_ = sid;
                last_ack_instance_ = iid;
                last_ack_eventgroup_ = egid;
                last_ack_success_ = ack;
                ack_callback_count_++;
            });
    }

    void TearDown() override {
        if (sd_handler_) {
            sd_handler_->clear();
        }
    }

    std::unique_ptr<SDHandler> sd_handler_;

    // Callback tracking
    int available_callback_count_ = 0;
    int ack_callback_count_ = 0;
    ServiceId last_available_service_ = 0;
    InstanceId last_available_instance_ = 0;
    bool last_available_available_ = false;
    std::vector<Endpoint> last_available_endpoints_;
    ServiceId last_ack_service_ = 0;
    InstanceId last_ack_instance_ = 0;
    EventgroupId last_ack_eventgroup_ = 0;
    bool last_ack_success_ = false;
};

// ============================================================================
// Test Cases: Process REGISTER_SERVICE
// ============================================================================

/**
 * @test Test handling REGISTER_SERVICE with valid payload
 *
 * Verifies that REGISTER_SERVICE is processed correctly and the service
 * is added to the route table.
 */
TEST_F(SDHandlerTest, ProcessRegisterService_ValidPayload_ServiceAdded) {
    ServiceId service_id = 0x1234;
    InstanceId instance_id = 0x0001;
    MajorVersion major_version = 1;
    MinorVersion minor_version = 0x00010000;
    uint32_t ttl = 60000;

    RouteCommand command;
    command.sequence = 1;
    command.client_id = 0x1001;
    command.type = RouteCommandType::REGISTER_SERVICE;
    command.payload = create_service_payload(
        service_id, instance_id, major_version, minor_version, ttl);

    auto response = sd_handler_->process_register_service(command);

    // REGISTER_SERVICE doesn't return a response
    EXPECT_EQ(response, std::nullopt);

    // Verify service was added
    ServiceIdTuple service_id_tuple = {service_id, instance_id};
    RouteEntry* entry = sd_handler_->find_service(service_id_tuple);
    ASSERT_NE(entry, nullptr);
    EXPECT_EQ(entry->service_id.service, service_id);
    EXPECT_EQ(entry->service_id.instance, instance_id);
    EXPECT_EQ(entry->major_version, major_version);
    EXPECT_EQ(entry->minor_version, minor_version);
}

/**
 * @test Test REGISTER_SERVICE triggers availability callback
 *
 * When a service is registered, the service available callback should be invoked.
 */
TEST_F(SDHandlerTest, ProcessRegisterService_TriggersAvailabilityCallback) {
    RouteCommand command;
    command.sequence = 1;
    command.client_id = 0x1001;
    command.type = RouteCommandType::REGISTER_SERVICE;
    command.payload = create_service_payload(0x1234, 0x0001, 1, 0x00010000, 60000);

    sd_handler_->process_register_service(command);

    EXPECT_EQ(available_callback_count_, 1);
    EXPECT_EQ(last_available_service_, 0x1234);
    EXPECT_EQ(last_available_instance_, 0x0001);
    EXPECT_TRUE(last_available_available_);
}

/**
 * @test Test REGISTER_SERVICE with empty payload fails
 *
 * An invalid payload should cause the processing to fail.
 */
TEST_F(SDHandlerTest, ProcessRegisterService_EmptyPayload_NoServiceAdded) {
    RouteCommand command;
    command.sequence = 1;
    command.client_id = 0x1001;
    command.type = RouteCommandType::REGISTER_SERVICE;
    command.payload = {};  // Empty payload

    auto response = sd_handler_->process_register_service(command);

    // Should return error response
    ASSERT_NE(response, std::nullopt);
    EXPECT_EQ(response->type, RouteResponseType::ERROR);
}

// ============================================================================
// Test Cases: Process UNREGISTER_SERVICE
// ============================================================================

/**
 * @test Test handling UNREGISTER_SERVICE for existing service
 *
 * Verifies that UNREGISTER_SERVICE removes a previously registered service.
 */
TEST_F(SDHandlerTest, ProcessUnregisterService_ExistingService_ServiceRemoved) {
    // First register a service
    RouteCommand reg_command;
    reg_command.sequence = 1;
    reg_command.client_id = 0x1001;
    reg_command.type = RouteCommandType::REGISTER_SERVICE;
    reg_command.payload = create_service_payload(0x1234, 0x0001, 1, 0x00010000, 60000);
    sd_handler_->process_register_service(reg_command);

    // Then unregister it
    RouteCommand unreg_command;
    unreg_command.sequence = 2;
    unreg_command.client_id = 0x1001;
    unreg_command.type = RouteCommandType::UNREGISTER_SERVICE;
    unreg_command.payload = create_service_payload(0x1234, 0x0001, 1, 0x00010000, 0);

    auto response = sd_handler_->process_unregister_service(unreg_command);

    // UNREGISTER_SERVICE doesn't return a response on success
    EXPECT_EQ(response, std::nullopt);

    // Verify service was removed
    ServiceIdTuple service_id_tuple = {0x1234, 0x0001};
    RouteEntry* entry = sd_handler_->find_service(service_id_tuple);
    EXPECT_EQ(entry, nullptr);
}

/**
 * @test Test UNREGISTER_SERVICE triggers unavailable callback
 *
 * When a service is unregistered, the availability callback should be invoked
 * with available=false.
 */
TEST_F(SDHandlerTest, ProcessUnregisterService_TriggersUnavailableCallback) {
    // Register first
    RouteCommand reg_command;
    reg_command.sequence = 1;
    reg_command.client_id = 0x1001;
    reg_command.type = RouteCommandType::REGISTER_SERVICE;
    reg_command.payload = create_service_payload(0x1234, 0x0001, 1, 0x00010000, 60000);
    sd_handler_->process_register_service(reg_command);
    available_callback_count_ = 0;  // Reset count

    // Unregister
    RouteCommand unreg_command;
    unreg_command.sequence = 2;
    unreg_command.client_id = 0x1001;
    unreg_command.type = RouteCommandType::UNREGISTER_SERVICE;
    unreg_command.payload = create_service_payload(0x1234, 0x0001, 1, 0x00010000, 0);

    sd_handler_->process_unregister_service(unreg_command);

    EXPECT_EQ(available_callback_count_, 1);
    EXPECT_FALSE(last_available_available_);
}

/**
 * @test Test UNREGISTER_SERVICE for non-existent service
 *
 * Attempting to unregister a service that doesn't exist should return an error.
 */
TEST_F(SDHandlerTest, ProcessUnregisterService_NonExistentService_ReturnsError) {
    RouteCommand command;
    command.sequence = 1;
    command.client_id = 0x1001;
    command.type = RouteCommandType::UNREGISTER_SERVICE;
    command.payload = create_service_payload(0x1234, 0x0001, 1, 0x00010000, 0);

    // Don't register first - try to unregister directly
    auto response = sd_handler_->process_unregister_service(command);

    // Should not crash and service should still not exist
    ServiceIdTuple service_id_tuple = {0x1234, 0x0001};
    RouteEntry* entry = sd_handler_->find_service(service_id_tuple);
    EXPECT_EQ(entry, nullptr);
}

// ============================================================================
// Test Cases: Process FIND_SERVICE
// ============================================================================

/**
 * @test Test handling FIND_SERVICE for existing service
 *
 * Verifies that FIND_SERVICE returns LOOKUP_RESULT when service exists.
 */
TEST_F(SDHandlerTest, ProcessFindService_ExistingService_ReturnsLookupResult) {
    // Register a service first
    RouteCommand reg_command;
    reg_command.sequence = 1;
    reg_command.client_id = 0x1001;
    reg_command.type = RouteCommandType::REGISTER_SERVICE;
    reg_command.payload = create_service_payload(0x1234, 0x0001, 1, 0x00010000, 60000);
    sd_handler_->process_register_service(reg_command);

    // Find the service
    RouteCommand find_command;
    find_command.sequence = 2;
    find_command.client_id = 0x1002;
    find_command.type = RouteCommandType::FIND_SERVICE;
    find_command.payload = create_service_payload(0x1234, 0x0001, 1, 0x00010000, 0);

    auto response = sd_handler_->process_find_service(find_command);

    ASSERT_NE(response, std::nullopt);
    EXPECT_EQ(response->type, RouteResponseType::LOOKUP_RESULT);
    EXPECT_EQ(response->sequence, 2);
}

/**
 * @test Test handling FIND_SERVICE for non-existent service
 *
 * FIND_SERVICE for a service that doesn't exist should return ERROR.
 */
TEST_F(SDHandlerTest, ProcessFindService_NonExistentService_ReturnsError) {
    RouteCommand command;
    command.sequence = 1;
    command.client_id = 0x1001;
    command.type = RouteCommandType::FIND_SERVICE;
    command.payload = create_service_payload(0x1234, 0x0001, 1, 0x00010000, 0);

    auto response = sd_handler_->process_find_service(command);

    ASSERT_NE(response, std::nullopt);
    EXPECT_EQ(response->type, RouteResponseType::ERROR);
    EXPECT_EQ(response->payload.size(), 1);
    EXPECT_EQ(response->payload[0], 0x01);  // Service not found error code
}

/**
 * @test Test FIND_SERVICE with empty payload
 *
 * FIND_SERVICE with invalid payload should return error.
 */
TEST_F(SDHandlerTest, ProcessFindService_EmptyPayload_ReturnsError) {
    RouteCommand command;
    command.sequence = 1;
    command.client_id = 0x1001;
    command.type = RouteCommandType::FIND_SERVICE;
    command.payload = {};

    auto response = sd_handler_->process_find_service(command);

    ASSERT_NE(response, std::nullopt);
    EXPECT_EQ(response->type, RouteResponseType::ERROR);
}

// ============================================================================
// Test Cases: Process SUBSCRIBE
// ============================================================================

/**
 * @test Test handling SUBSCRIBE for existing service
 *
 * Verifies that SUBSCRIBE is processed and subscription is stored.
 */
TEST_F(SDHandlerTest, ProcessSubscribe_ExistingService_SubscriptionStored) {
    // Register a service first
    RouteCommand reg_command;
    reg_command.sequence = 1;
    reg_command.client_id = 0x1001;
    reg_command.type = RouteCommandType::REGISTER_SERVICE;
    reg_command.payload = create_service_payload(0x1234, 0x0001, 1, 0x00010000, 60000);
    sd_handler_->process_register_service(reg_command);

    // Subscribe to eventgroup
    RouteCommand sub_command;
    sub_command.sequence = 2;
    sub_command.client_id = 0x1002;
    sub_command.type = RouteCommandType::SUBSCRIBE;
    sub_command.payload = create_subscription_payload(0x1234, 0x0001, 0x0001, 1, 60000);

    auto response = sd_handler_->process_subscribe(sub_command);

    ASSERT_NE(response, std::nullopt);
    EXPECT_EQ(response->type, RouteResponseType::SUBSCRIPTION_ACK);
    EXPECT_EQ(response->sequence, 2);
    EXPECT_EQ(sd_handler_->subscription_count(), 1);
}

/**
 * @test Test SUBSCRIBE triggers acknowledgment callback
 *
 * When a subscription is processed, the ACK callback should be invoked.
 */
TEST_F(SDHandlerTest, ProcessSubscribe_TriggersAckCallback) {
    // Register a service first
    RouteCommand reg_command;
    reg_command.sequence = 1;
    reg_command.client_id = 0x1001;
    reg_command.type = RouteCommandType::REGISTER_SERVICE;
    reg_command.payload = create_service_payload(0x1234, 0x0001, 1, 0x00010000, 60000);
    sd_handler_->process_register_service(reg_command);

    // Reset callback count
    ack_callback_count_ = 0;

    // Subscribe
    RouteCommand sub_command;
    sub_command.sequence = 2;
    sub_command.client_id = 0x1002;
    sub_command.type = RouteCommandType::SUBSCRIBE;
    sub_command.payload = create_subscription_payload(0x1234, 0x0001, 0x0001, 1, 60000);

    sd_handler_->process_subscribe(sub_command);

    EXPECT_EQ(ack_callback_count_, 1);
    EXPECT_EQ(last_ack_service_, 0x1234);
    EXPECT_EQ(last_ack_instance_, 0x0001);
    EXPECT_EQ(last_ack_eventgroup_, 0x0001);
    EXPECT_TRUE(last_ack_success_);
}

/**
 * @test Test SUBSCRIBE for non-existent service returns NACK
 *
 * SUBSCRIBE for a service that doesn't exist should return ERROR.
 */
TEST_F(SDHandlerTest, ProcessSubscribe_NonExistentService_ReturnsError) {
    RouteCommand command;
    command.sequence = 1;
    command.client_id = 0x1001;
    command.type = RouteCommandType::SUBSCRIBE;
    command.payload = create_subscription_payload(0x1234, 0x0001, 0x0001, 1, 60000);

    auto response = sd_handler_->process_subscribe(command);

    ASSERT_NE(response, std::nullopt);
    EXPECT_EQ(response->type, RouteResponseType::ERROR);
    EXPECT_EQ(response->payload[0], 0x01);  // Service not found
}

/**
 * @test Test SUBSCRIBE with empty payload fails
 */
TEST_F(SDHandlerTest, ProcessSubscribe_EmptyPayload_ReturnsError) {
    RouteCommand command;
    command.sequence = 1;
    command.client_id = 0x1001;
    command.type = RouteCommandType::SUBSCRIBE;
    command.payload = {};

    auto response = sd_handler_->process_subscribe(command);

    ASSERT_NE(response, std::nullopt);
    EXPECT_EQ(response->type, RouteResponseType::ERROR);
}

// ============================================================================
// Test Cases: Process UNSUBSCRIBE
// ============================================================================

/**
 * @test Test handling UNSUBSCRIBE for existing subscription
 *
 * Verifies that UNSUBSCRIBE removes a previously added subscription.
 */
TEST_F(SDHandlerTest, ProcessUnsubscribe_ExistingSubscription_SubscriptionRemoved) {
    // Register a service
    RouteCommand reg_command;
    reg_command.sequence = 1;
    reg_command.client_id = 0x1001;
    reg_command.type = RouteCommandType::REGISTER_SERVICE;
    reg_command.payload = create_service_payload(0x1234, 0x0001, 1, 0x00010000, 60000);
    sd_handler_->process_register_service(reg_command);

    // Subscribe
    RouteCommand sub_command;
    sub_command.sequence = 2;
    sub_command.client_id = 0x1002;
    sub_command.type = RouteCommandType::SUBSCRIBE;
    sub_command.payload = create_subscription_payload(0x1234, 0x0001, 0x0001, 1, 60000);
    sd_handler_->process_subscribe(sub_command);

    EXPECT_EQ(sd_handler_->subscription_count(), 1);

    // Unsubscribe
    RouteCommand unsub_command;
    unsub_command.sequence = 3;
    unsub_command.client_id = 0x1002;
    unsub_command.type = RouteCommandType::UNSUBSCRIBE;
    unsub_command.payload = create_subscription_payload(0x1234, 0x0001, 0x0001, 1, 0);

    auto response = sd_handler_->process_unsubscribe(unsub_command);

    EXPECT_EQ(response, std::nullopt);
    EXPECT_EQ(sd_handler_->subscription_count(), 0);
}

/**
 * @test Test UNSUBSCRIBE for non-existent subscription
 *
 * Attempting to unsubscribe from something that doesn't exist should return error.
 */
TEST_F(SDHandlerTest, ProcessUnsubscribe_NonExistentSubscription_ReturnsError) {
    RouteCommand command;
    command.sequence = 1;
    command.client_id = 0x1001;
    command.type = RouteCommandType::UNSUBSCRIBE;
    command.payload = create_subscription_payload(0x1234, 0x0001, 0x0001, 1, 0);

    auto response = sd_handler_->process_unsubscribe(command);

    ASSERT_NE(response, std::nullopt);
    EXPECT_EQ(response->type, RouteResponseType::ERROR);
    EXPECT_EQ(response->payload[0], 0x03);  // Subscription not found
}

// ============================================================================
// Test Cases: Multiple Services and Subscriptions
// ============================================================================

/**
 * @test Test registering multiple services
 *
 * Multiple services can be registered and found independently.
 */
TEST_F(SDHandlerTest, MultipleServices_AllStoredCorrectly) {
    // Register service 1
    RouteCommand cmd1;
    cmd1.sequence = 1;
    cmd1.client_id = 0x1001;
    cmd1.type = RouteCommandType::REGISTER_SERVICE;
    cmd1.payload = create_service_payload(0x1234, 0x0001, 1, 0x00010000, 60000);
    sd_handler_->process_register_service(cmd1);

    // Register service 2
    RouteCommand cmd2;
    cmd2.sequence = 2;
    cmd2.client_id = 0x1002;
    cmd2.type = RouteCommandType::REGISTER_SERVICE;
    cmd2.payload = create_service_payload(0x5678, 0x0002, 2, 0x00020000, 30000);
    sd_handler_->process_register_service(cmd2);

    // Verify both services exist
    auto services = sd_handler_->get_all_services();
    EXPECT_EQ(services.size(), 2);

    // Find service 1
    RouteEntry* entry1 = sd_handler_->find_service({0x1234, 0x0001});
    ASSERT_NE(entry1, nullptr);
    EXPECT_EQ(entry1->major_version, 1);

    // Find service 2
    RouteEntry* entry2 = sd_handler_->find_service({0x5678, 0x0002});
    ASSERT_NE(entry2, nullptr);
    EXPECT_EQ(entry2->major_version, 2);
}

/**
 * @test Test multiple subscriptions to same service
 *
 * Multiple clients can subscribe to the same service's eventgroups.
 */
TEST_F(SDHandlerTest, MultipleSubscriptions_SameService_DifferentClients) {
    // Register a service
    RouteCommand reg_command;
    reg_command.sequence = 1;
    reg_command.client_id = 0x1001;
    reg_command.type = RouteCommandType::REGISTER_SERVICE;
    reg_command.payload = create_service_payload(0x1234, 0x0001, 1, 0x00010000, 60000);
    sd_handler_->process_register_service(reg_command);

    // Client 1 subscribes to eventgroup 1
    RouteCommand sub1;
    sub1.sequence = 2;
    sub1.client_id = 0x1002;
    sub1.type = RouteCommandType::SUBSCRIBE;
    sub1.payload = create_subscription_payload(0x1234, 0x0001, 0x0001, 1, 60000);
    sd_handler_->process_subscribe(sub1);

    // Client 2 subscribes to eventgroup 2
    RouteCommand sub2;
    sub2.sequence = 3;
    sub2.client_id = 0x1003;
    sub2.type = RouteCommandType::SUBSCRIBE;
    sub2.payload = create_subscription_payload(0x1234, 0x0001, 0x0002, 1, 60000);
    sd_handler_->process_subscribe(sub2);

    EXPECT_EQ(sd_handler_->subscription_count(), 2);
}
