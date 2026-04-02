#pragma once

#include "types.h"
#include <map>
#include <mutex>
#include <chrono>
#include <functional>

namespace moss {
namespace mrouting {

// Route table entry for services
struct RouteEntry {
    msomeip::ServiceIdTuple service_id;
    msomeip::MajorVersion major_version;
    msomeip::MinorVersion minor_version;
    std::vector<msomeip::Endpoint> endpoints;
    std::chrono::steady_clock::time_point ttl_expire;
    bool is_local;
    uint32_t client_id; // Client that registered this service
};

// Route table entry for subscriptions
struct SubscriptionRouteEntry {
    msomeip::ServiceIdTuple service_id;
    msomeip::EventgroupId eventgroup_id;
    msomeip::MajorVersion major_version;
    std::vector<msomeip::Endpoint> subscribers;
    std::chrono::steady_clock::time_point ttl_expire;
};

// Client heartbeat tracking
struct ClientInfo {
    uint32_t client_id;
    std::chrono::steady_clock::time_point last_heartbeat;
    uint8_t missed_heartbeats;
};

class RouteTable {
public:
    RouteTable() = default;

    // Service registration
    bool register_service(const ServiceRegistryEntry& entry, uint32_t client_id);
    bool unregister_service(msomeip::ServiceId service_id, msomeip::InstanceId instance_id);
    bool unregister_client_services(uint32_t client_id);

    // Service lookup
    std::optional<ServiceRegistryEntry> find_service(msomeip::ServiceId service_id,
                                                      msomeip::InstanceId instance_id) const;
    std::vector<ServiceRegistryEntry> find_services(msomeip::ServiceId service_id) const;

    // Subscription management
    bool subscribe(const SubscriptionEntry& entry);
    bool unsubscribe(msomeip::ServiceId service_id,
                     msomeip::InstanceId instance_id,
                     msomeip::EventgroupId eventgroup_id);
    bool unsubscribe_client(uint32_t client_id);

    // Get subscribers for a service/eventgroup
    std::vector<msomeip::Endpoint> get_subscribers(msomeip::ServiceId service_id,
                                                   msomeip::InstanceId instance_id,
                                                   msomeip::EventgroupId eventgroup_id) const;

    // TTL management
    void check_ttl_expiration();
    std::vector<ServiceRegistryEntry> get_expired_services();
    std::vector<std::pair<msomeip::ServiceIdTuple, msomeip::EventgroupId>> get_expired_subscriptions();

    // Heartbeat
    bool update_heartbeat(uint32_t client_id);
    std::vector<uint32_t> get_dead_clients(uint8_t max_missed);

    // Get all services
    std::vector<ServiceRegistryEntry> get_all_services() const;

    // Get all subscriptions
    std::vector<SubscriptionRouteEntry> get_all_subscriptions() const;

    // Clear all entries
    void clear();

    // Set callback for service availability changes
    void set_service_available_callback(std::function<void(ServiceRegistryEntry, bool)> callback);

    // Set callback for subscription changes
    void set_subscription_callback(std::function<void(SubscriptionRouteEntry, bool)> callback);

private:
    mutable std::mutex services_mutex_;
    std::map<msomeip::ServiceIdTuple, RouteEntry> services_;

    mutable std::mutex subscriptions_mutex_;
    std::map<std::tuple<msomeip::ServiceId, msomeip::InstanceId, msomeip::EventgroupId>,
             SubscriptionRouteEntry> subscriptions_;

    mutable std::mutex clients_mutex_;
    std::map<uint32_t, ClientInfo> clients_;

    std::function<void(ServiceRegistryEntry, bool)> service_available_callback_;
    std::function<void(SubscriptionRouteEntry, bool)> subscription_callback_;

    static constexpr uint8_t DEFAULT_TTL_MULTIPLIER = 3;
};

}  // namespace mrouting
}  // namespace moss
