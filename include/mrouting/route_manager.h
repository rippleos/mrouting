#pragma once

#include "types.h"
#include "shm_interface.h"
#include "route_table.h"
#include "endpoint_manager.h"
#include "sd_handler.h"
#include <atomic>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <functional>

namespace moss {
namespace mrouting {

class RouteManager {
public:
    RouteManager();
    ~RouteManager();

    // Initialize with shared memory name
    bool init(const std::string& shm_name, size_t shm_size = DEFAULT_SHM_SIZE);

    // Start the routing manager
    bool start();

    // Stop the routing manager
    void stop();

    // Check if running
    bool is_running() const { return running_.load(); }

    // Service registration (called by SD handler)
    bool register_service(const ServiceRegistryEntry& entry, uint32_t client_id);

    // Service unregistration
    bool unregister_service(msomeip::ServiceId service_id, msomeip::InstanceId instance_id);

    // Find service
    std::optional<ServiceRegistryEntry> find_service(msomeip::ServiceId service_id,
                                                       msomeip::InstanceId instance_id) const;

    // Find all services with given service ID
    std::vector<ServiceRegistryEntry> find_services(msomeip::ServiceId service_id) const;

    // Subscribe
    bool subscribe(const SubscriptionEntry& entry);

    // Unsubscribe
    bool unsubscribe(msomeip::ServiceId service_id,
                     msomeip::InstanceId instance_id,
                     msomeip::EventgroupId eventgroup_id);

    // Get subscribers
    std::vector<msomeip::Endpoint> get_subscribers(msomeip::ServiceId service_id,
                                                   msomeip::InstanceId instance_id,
                                                   msomeip::EventgroupId eventgroup_id) const;

    // Update heartbeat
    bool update_heartbeat(uint32_t client_id);

    // Get shared memory interface
    ShmInterface* get_shm_interface() { return &shm_interface_; }

    // Configuration
    void set_heartbeat_interval_ms(uint32_t interval_ms) { heartbeat_interval_ms_ = interval_ms; }
    void set_heartbeat_max_miss(uint8_t max_miss) { heartbeat_max_miss_ = max_miss; }

private:
    // Main worker thread
    void worker_thread();

    // Process commands from shared memory
    void process_commands();

    // Send responses to clients
    void send_response_to_client(const RouteResponse& rsp);

    // Broadcast service availability
    void broadcast_service_available(const ServiceRegistryEntry& entry);
    void broadcast_service_unavailable(const ServiceRegistryEntry& entry);

    // Shared memory interface
    ShmInterface shm_interface_;

    // Route table
    RouteTable route_table_;

    // Endpoint manager
    EndpointManager endpoint_manager_;

    // SD handler
    SdHandler sd_handler_;

    // Worker thread
    std::thread worker_thread_;

    // Control flags
    std::atomic<bool> running_{false};
    std::atomic<bool> stop_requested_{false};

    // Configuration
    uint32_t heartbeat_interval_ms_ = 1000;
    uint8_t heartbeat_max_miss_ = 3;

    // Mutex for clients map
    std::mutex clients_mutex_;
    std::map<uint32_t, int> client_fds_; // client_id -> notify fd

    // Sequence counter
    std::atomic<uint32_t> next_sequence_{1};

    // Shared memory name
    std::string shm_name_;
};

}  // namespace mrouting
}  // namespace moss
