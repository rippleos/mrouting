/**
 * @file route_table_test.cpp
 * @brief Unit tests for RouteTable component
 *
 * Tests service registration, unregistration, lookup, TTL expiration,
 * and subscription management.
 */

#include <gtest/gtest.h>
#include <chrono>
#include <vector>
#include <map>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <thread>
#include <condition_variable>

#include <msomeip/types.h>

// ============================================================================
// Mock Types and Structures (based on MRouting_Architecture.md)
// ============================================================================

namespace mrouting {
namespace test {

using namespace moss::msomeip;

// Route entry representing a registered service
struct RouteEntry {
    ServiceIdTuple service_id;
    MajorVersion major_version;
    MinorVersion minor_version;
    std::vector<Endpoint> endpoints;
    std::chrono::steady_clock::time_point ttl_expire;
    bool is_local;
    uint16_t client_id;
};

// Subscription entry representing a service subscription
struct SubscriptionEntry {
    ServiceIdTuple service_id;
    EventgroupId eventgroup_id;
    std::vector<Endpoint> subscribers;
    MajorVersion major_version;
    uint32_t ttl;
    std::chrono::steady_clock::time_point ttl_expire;
};

// RouteTable class under test
class RouteTable {
public:
    RouteTable() = default;

    /**
     * @brief Register a service
     * @param service_id Service and instance ID
     * @param major_version Major version
     * @param minor_version Minor version
     * @param endpoints List of service endpoints
     * @param ttl Time to live in milliseconds
     * @param is_local Whether this is a local service
     * @param client_id Client ID of the registering application
     * @return true if registration succeeded
     */
    bool register_service(const ServiceIdTuple& service_id,
                          MajorVersion major_version,
                          MinorVersion minor_version,
                          const std::vector<Endpoint>& endpoints,
                          uint32_t ttl,
                          bool is_local,
                          uint16_t client_id) {
        std::unique_lock lock(mutex_);

        auto now = std::chrono::steady_clock::now();
        auto ttl_duration = std::chrono::milliseconds(ttl);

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

    /**
     * @brief Unregister a service
     * @param service_id Service and instance ID
     * @return true if unregistration succeeded
     */
    bool unregister_service(const ServiceIdTuple& service_id) {
        std::unique_lock lock(mutex_);
        auto it = entries_.find(service_id);
        if (it == entries_.end()) {
            return false;
        }
        entries_.erase(it);
        return true;
    }

    /**
     * @brief Find a service by service ID
     * @param service_id Service and instance ID
     * @return Pointer to route entry if found, nullptr otherwise
     */
    RouteEntry* find_service(const ServiceIdTuple& service_id) {
        std::shared_lock lock(mutex_);
        auto it = entries_.find(service_id);
        if (it == entries_.end()) {
            return nullptr;
        }
        return &it->second;
    }

    /**
     * @brief Check if a service has expired based on TTL
     * @param service_id Service and instance ID
     * @return true if service is expired
     */
    bool is_service_expired(const ServiceIdTuple& service_id) {
        std::shared_lock lock(mutex_);
        auto it = entries_.find(service_id);
        if (it == entries_.end()) {
            return true;
        }
        auto now = std::chrono::steady_clock::now();
        return now > it->second.ttl_expire;
    }

    /**
     * @brief Get all expired services
     * @return Vector of expired service IDs
     */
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

    /**
     * @brief Subscribe to an eventgroup
     * @param service_id Service and instance ID
     * @param eventgroup_id Eventgroup ID
     * @param subscriber Subscriber endpoint
     * @param major_version Major version
     * @param ttl Subscription TTL
     * @return true if subscription succeeded
     */
    bool subscribe(const ServiceIdTuple& service_id,
                   EventgroupId eventgroup_id,
                   const Endpoint& subscriber,
                   MajorVersion major_version,
                   uint32_t ttl) {
        std::unique_lock lock(subscription_mutex_);

        auto now = std::chrono::steady_clock::now();
        auto ttl_duration = std::chrono::milliseconds(ttl);

        SubscriptionEntry entry;
        entry.service_id = service_id;
        entry.eventgroup_id = eventgroup_id;
        entry.subscribers.push_back(subscriber);
        entry.major_version = major_version;
        entry.ttl = ttl;
        entry.ttl_expire = now + ttl_duration;

        auto key = std::make_pair(service_id, eventgroup_id);
        subscriptions_[key] = entry;
        return true;
    }

    /**
     * @brief Unsubscribe from an eventgroup
     * @param service_id Service and instance ID
     * @param eventgroup_id Eventgroup ID
     * @return true if unsubscription succeeded
     */
    bool unsubscribe(const ServiceIdTuple& service_id, EventgroupId eventgroup_id) {
        std::unique_lock lock(subscription_mutex_);
        auto key = std::make_pair(service_id, eventgroup_id);
        auto it = subscriptions_.find(key);
        if (it == subscriptions_.end()) {
            return false;
        }
        subscriptions_.erase(it);
        return true;
    }

    /**
     * @brief Find subscription for a service/eventgroup
     * @param service_id Service and instance ID
     * @param eventgroup_id Eventgroup ID
     * @return Pointer to subscription entry if found
     */
    SubscriptionEntry* find_subscription(const ServiceIdTuple& service_id,
                                          EventgroupId eventgroup_id) {
        std::shared_lock lock(subscription_mutex_);
        auto key = std::make_pair(service_id, eventgroup_id);
        auto it = subscriptions_.find(key);
        if (it == subscriptions_.end()) {
            return nullptr;
        }
        return &it->second;
    }

    /**
     * @brief Clear all entries (for testing cleanup)
     */
    void clear() {
        std::unique_lock lock(mutex_);
        entries_.clear();
        std::unique_lock sub_lock(subscription_mutex_);
        subscriptions_.clear();
    }

    /**
     * @brief Get number of registered services
     */
    size_t size() const {
        std::shared_lock lock(mutex_);
        return entries_.size();
    }

    /**
     * @brief Get number of subscriptions
     */
    size_t subscription_count() const {
        std::shared_lock lock(subscription_mutex_);
        return subscriptions_.size();
    }

private:
    mutable std::shared_mutex mutex_;
    mutable std::shared_mutex subscription_mutex_;
    std::map<ServiceIdTuple, RouteEntry> entries_;
    std::map<std::pair<ServiceIdTuple, EventgroupId>, SubscriptionEntry> subscriptions_;
};

} // namespace test
} // namespace mrouting

using namespace mrouting::test;

// ============================================================================
// Test Fixtures
// ============================================================================

class RouteTableTest : public ::testing::Test {
protected:
    void SetUp() override {
        // Setup: create fresh RouteTable for each test
        route_table_ = std::make_unique<RouteTable>();
    }

    void TearDown() override {
        // Cleanup
        if (route_table_) {
            route_table_->clear();
        }
    }

    std::unique_ptr<RouteTable> route_table_;
};

// ============================================================================
// Test Cases: Service Registration
// ============================================================================

/**
 * @test Test service registration with valid parameters
 *
 * Verifies that a service can be successfully registered with all required
 * parameters including service ID, version, endpoints, TTL, and client ID.
 */
TEST_F(RouteTableTest, RegisterService_ValidParams_Success) {
    ServiceIdTuple service_id = {0x1234, 0x0001};
    MajorVersion major_version = 1;
    MinorVersion minor_version = 0x00010000;
    std::vector<Endpoint> endpoints = {{"192.168.1.100", 30500, IpProtocol::UDP}};
    uint32_t ttl = 60000;
    bool is_local = true;
    uint16_t client_id = 0x1001;

    bool result = route_table_->register_service(
        service_id, major_version, minor_version, endpoints, ttl, is_local, client_id);

    EXPECT_TRUE(result);
    EXPECT_EQ(route_table_->size(), 1);
}

/**
 * @test Test registering multiple services
 *
 * Verifies that multiple different services can be registered concurrently
 * and each is stored correctly.
 */
TEST_F(RouteTableTest, RegisterService_MultipleServices_AllStored) {
    // Register first service
    ServiceIdTuple service1 = {0x1234, 0x0001};
    EXPECT_TRUE(route_table_->register_service(
        service1, 1, 0x00010000, {{"192.168.1.100", 30500, IpProtocol::UDP}},
        60000, true, 0x1001));

    // Register second service
    ServiceIdTuple service2 = {0x5678, 0x0002};
    EXPECT_TRUE(route_table_->register_service(
        service2, 2, 0x00020000, {{"192.168.1.101", 30501, IpProtocol::TCP}},
        30000, false, 0x1002));

    EXPECT_EQ(route_table_->size(), 2);
}

/**
 * @test Test registering same service twice (update)
 *
 * When the same service is registered again, it should update the existing entry.
 */
TEST_F(RouteTableTest, RegisterService_SameServiceTwice_UpdatesEntry) {
    ServiceIdTuple service_id = {0x1234, 0x0001};
    MinorVersion original_minor = 0x00010000;
    MinorVersion updated_minor = 0x00010001;

    // First registration
    route_table_->register_service(
        service_id, 1, original_minor, {{"192.168.1.100", 30500, IpProtocol::UDP}},
        60000, true, 0x1001);

    // Second registration with updated minor version
    route_table_->register_service(
        service_id, 1, updated_minor, {{"192.168.1.100", 30500, IpProtocol::UDP}},
        60000, true, 0x1001);

    // Should still have only one entry
    EXPECT_EQ(route_table_->size(), 1);

    // Find and verify the updated version
    RouteEntry* entry = route_table_->find_service(service_id);
    ASSERT_NE(entry, nullptr);
    EXPECT_EQ(entry->minor_version, updated_minor);
}

// ============================================================================
// Test Cases: Service Unregistration
// ============================================================================

/**
 * @test Test successful service unregistration
 *
 * Verifies that a previously registered service can be successfully removed.
 */
TEST_F(RouteTableTest, UnregisterService_ExistingService_Success) {
    ServiceIdTuple service_id = {0x1234, 0x0001};
    route_table_->register_service(
        service_id, 1, 0x00010000, {{"192.168.1.100", 30500, IpProtocol::UDP}},
        60000, true, 0x1001);

    bool result = route_table_->unregister_service(service_id);

    EXPECT_TRUE(result);
    EXPECT_EQ(route_table_->size(), 0);
}

/**
 * @test Test unregistering non-existent service
 *
 * Attempting to unregister a service that doesn't exist should return false.
 */
TEST_F(RouteTableTest, UnregisterService_NonExistentService_ReturnsFalse) {
    ServiceIdTuple service_id = {0x1234, 0x0001};

    bool result = route_table_->unregister_service(service_id);

    EXPECT_FALSE(result);
}

/**
 * @test Test unregistering already unregistered service
 *
 * After a service is unregistered, attempting to unregister again should fail.
 */
TEST_F(RouteTableTest, UnregisterService_AlreadyUnregistered_ReturnsFalse) {
    ServiceIdTuple service_id = {0x1234, 0x0001};
    route_table_->register_service(
        service_id, 1, 0x00010000, {{"192.168.1.100", 30500, IpProtocol::UDP}},
        60000, true, 0x1001);

    route_table_->unregister_service(service_id);
    bool result = route_table_->unregister_service(service_id);

    EXPECT_FALSE(result);
}

// ============================================================================
// Test Cases: Service Lookup
// ============================================================================

/**
 * @test Test finding an existing service
 *
 * Verifies that find_service returns the correct entry for a registered service.
 */
TEST_F(RouteTableTest, FindService_ExistingService_ReturnsEntry) {
    ServiceIdTuple service_id = {0x1234, 0x0001};
    MajorVersion major_version = 1;
    MinorVersion minor_version = 0x00010000;
    std::vector<Endpoint> endpoints = {{"192.168.1.100", 30500, IpProtocol::UDP}};
    uint32_t ttl = 60000;
    bool is_local = true;
    uint16_t client_id = 0x1001;

    route_table_->register_service(
        service_id, major_version, minor_version, endpoints, ttl, is_local, client_id);

    RouteEntry* entry = route_table_->find_service(service_id);

    ASSERT_NE(entry, nullptr);
    EXPECT_EQ(entry->service_id.service, 0x1234);
    EXPECT_EQ(entry->service_id.instance, 0x0001);
    EXPECT_EQ(entry->major_version, major_version);
    EXPECT_EQ(entry->minor_version, minor_version);
    EXPECT_EQ(entry->is_local, is_local);
    EXPECT_EQ(entry->client_id, client_id);
    EXPECT_EQ(entry->endpoints.size(), 1);
    EXPECT_EQ(entry->endpoints[0].address, "192.168.1.100");
    EXPECT_EQ(entry->endpoints[0].port, 30500);
}

/**
 * @test Test finding a non-existent service
 *
 * find_service should return nullptr for services that are not registered.
 */
TEST_F(RouteTableTest, FindService_NonExistentService_ReturnsNullptr) {
    ServiceIdTuple service_id = {0x1234, 0x0001};

    RouteEntry* entry = route_table_->find_service(service_id);

    EXPECT_EQ(entry, nullptr);
}

/**
 * @test Test finding service after unregistration
 *
 * After a service is unregistered, find_service should no longer find it.
 */
TEST_F(RouteTableTest, FindService_AfterUnregistration_ReturnsNullptr) {
    ServiceIdTuple service_id = {0x1234, 0x0001};
    route_table_->register_service(
        service_id, 1, 0x00010000, {{"192.168.1.100", 30500, IpProtocol::UDP}},
        60000, true, 0x1001);

    route_table_->unregister_service(service_id);

    RouteEntry* entry = route_table_->find_service(service_id);
    EXPECT_EQ(entry, nullptr);
}

// ============================================================================
// Test Cases: TTL Expiration
// ============================================================================

/**
 * @test Test TTL expiration detection
 *
 * Verifies that is_service_expired correctly identifies when a service TTL
 * has expired.
 */
TEST_F(RouteTableTest, IsServiceExpired_ExpiredService_ReturnsTrue) {
    ServiceIdTuple service_id = {0x1234, 0x0001};
    // Register with very short TTL (1ms)
    route_table_->register_service(
        service_id, 1, 0x00010000, {{"192.168.1.100", 30500, IpProtocol::UDP}},
        1, true, 0x1001);

    // Wait for TTL to expire
    std::this_thread::sleep_for(std::chrono::milliseconds(10));

    bool expired = route_table_->is_service_expired(service_id);
    EXPECT_TRUE(expired);
}

/**
 * @test Test TTL not expired
 *
 * For a service with a long TTL that hasn't expired yet, is_service_expired
 * should return false.
 */
TEST_F(RouteTableTest, IsServiceExpired_ValidTTL_ReturnsFalse) {
    ServiceIdTuple service_id = {0x1234, 0x0001};
    // Register with very long TTL (1 hour)
    route_table_->register_service(
        service_id, 1, 0x00010000, {{"192.168.1.100", 30500, IpProtocol::UDP}},
        3600000, true, 0x1001);

    bool expired = route_table_->is_service_expired(service_id);
    EXPECT_FALSE(expired);
}

/**
 * @test Test getting expired services list
 *
 * Verifies that get_expired_services returns all services whose TTL has expired.
 */
TEST_F(RouteTableTest, GetExpiredServices_MixedEntries_ReturnsOnlyExpired) {
    // Register service with short TTL
    ServiceIdTuple short_ttl_service = {0x1234, 0x0001};
    route_table_->register_service(
        short_ttl_service, 1, 0x00010000, {{"192.168.1.100", 30500, IpProtocol::UDP}},
        1, true, 0x1001);

    // Register service with long TTL
    ServiceIdTuple long_ttl_service = {0x5678, 0x0002};
    route_table_->register_service(
        long_ttl_service, 1, 0x00010000, {{"192.168.1.101", 30501, IpProtocol::UDP}},
        3600000, true, 0x1002);

    // Wait for short TTL to expire
    std::this_thread::sleep_for(std::chrono::milliseconds(10));

    std::vector<ServiceIdTuple> expired = route_table_->get_expired_services();

    EXPECT_EQ(expired.size(), 1);
    EXPECT_EQ(expired[0].service, 0x1234);
}

/**
 * @test Test expiration for non-existent service
 *
 * A non-existent service should be considered expired.
 */
TEST_F(RouteTableTest, IsServiceExpired_NonExistentService_ReturnsTrue) {
    ServiceIdTuple service_id = {0x1234, 0x0001};

    bool expired = route_table_->is_service_expired(service_id);

    EXPECT_TRUE(expired);
}

// ============================================================================
// Test Cases: Subscribe/Unsubscribe
// ============================================================================

/**
 * @test Test successful subscription
 *
 * Verifies that a client can subscribe to an eventgroup and the subscription
 * is stored correctly.
 */
TEST_F(RouteTableTest, Subscribe_ValidParams_Success) {
    ServiceIdTuple service_id = {0x1234, 0x0001};
    EventgroupId eventgroup_id = 0x0001;
    Endpoint subscriber = {"192.168.1.200", 30510, IpProtocol::UDP};
    MajorVersion major_version = 1;
    uint32_t ttl = 60000;

    bool result = route_table_->subscribe(
        service_id, eventgroup_id, subscriber, major_version, ttl);

    EXPECT_TRUE(result);
    EXPECT_EQ(route_table_->subscription_count(), 1);
}

/**
 * @test Test finding subscription
 *
 * Verifies that a subscription can be found after being created.
 */
TEST_F(RouteTableTest, FindSubscription_ExistingSubscription_ReturnsEntry) {
    ServiceIdTuple service_id = {0x1234, 0x0001};
    EventgroupId eventgroup_id = 0x0001;
    Endpoint subscriber = {"192.168.1.200", 30510, IpProtocol::UDP};

    route_table_->subscribe(service_id, eventgroup_id, subscriber, 1, 60000);

    SubscriptionEntry* entry = route_table_->find_subscription(service_id, eventgroup_id);

    ASSERT_NE(entry, nullptr);
    EXPECT_EQ(entry->eventgroup_id, eventgroup_id);
    EXPECT_EQ(entry->subscribers.size(), 1);
    EXPECT_EQ(entry->subscribers[0].address, "192.168.1.200");
}

/**
 * @test Test successful unsubscription
 *
 * Verifies that a subscription can be cancelled.
 */
TEST_F(RouteTableTest, Unsubscribe_ExistingSubscription_Success) {
    ServiceIdTuple service_id = {0x1234, 0x0001};
    EventgroupId eventgroup_id = 0x0001;
    Endpoint subscriber = {"192.168.1.200", 30510, IpProtocol::UDP};

    route_table_->subscribe(service_id, eventgroup_id, subscriber, 1, 60000);
    bool result = route_table_->unsubscribe(service_id, eventgroup_id);

    EXPECT_TRUE(result);
    EXPECT_EQ(route_table_->subscription_count(), 0);
}

/**
 * @test Test unsubscribing non-existent subscription
 *
 * Attempting to unsubscribe from something that doesn't exist should fail.
 */
TEST_F(RouteTableTest, Unsubscribe_NonExistentSubscription_ReturnsFalse) {
    ServiceIdTuple service_id = {0x1234, 0x0001};
    EventgroupId eventgroup_id = 0x0001;

    bool result = route_table_->unsubscribe(service_id, eventgroup_id);

    EXPECT_FALSE(result);
}

/**
 * @test Test subscription TTL expiration
 *
 * Verifies that a subscription with expired TTL is properly detected.
 */
TEST_F(RouteTableTest, Subscribe_ExpiredTTL_SubscriptionDetectedExpired) {
    ServiceIdTuple service_id = {0x1234, 0x0001};
    EventgroupId eventgroup_id = 0x0001;
    Endpoint subscriber = {"192.168.1.200", 30510, IpProtocol::UDP};

    // Subscribe with 1ms TTL
    route_table_->subscribe(service_id, eventgroup_id, subscriber, 1, 1);

    // Wait for TTL to expire
    std::this_thread::sleep_for(std::chrono::milliseconds(10));

    SubscriptionEntry* entry = route_table_->find_subscription(service_id, eventgroup_id);
    ASSERT_NE(entry, nullptr);

    // The entry itself should be considered expired
    auto now = std::chrono::steady_clock::now();
    EXPECT_TRUE(now > entry->ttl_expire);
}

/**
 * @test Test finding non-existent subscription
 *
 * Finding a subscription that doesn't exist should return nullptr.
 */
TEST_F(RouteTableTest, FindSubscription_NonExistent_ReturnsNullptr) {
    ServiceIdTuple service_id = {0x1234, 0x0001};
    EventgroupId eventgroup_id = 0x0001;

    SubscriptionEntry* entry = route_table_->find_subscription(service_id, eventgroup_id);

    EXPECT_EQ(entry, nullptr);
}
