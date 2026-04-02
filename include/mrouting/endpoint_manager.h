#pragma once

#include "types.h"
#include <map>
#include <vector>
#include <mutex>
#include <optional>

namespace moss {
namespace mrouting {

// Endpoint information with metadata
struct EndpointInfo {
    msomeip::Endpoint endpoint;
    msomeip::ServiceId service_id;
    msomeip::InstanceId instance_id;
    bool is_reliable;
    uint32_t use_count;
};

class EndpointManager {
public:
    EndpointManager() = default;

    // Add endpoint for a service
    void add_endpoint(msomeip::ServiceId service_id,
                      msomeip::InstanceId instance_id,
                      const msomeip::Endpoint& endpoint);

    // Remove endpoint for a service
    void remove_endpoint(msomeip::ServiceId service_id,
                         msomeip::InstanceId instance_id,
                         const msomeip::Endpoint& endpoint);

    // Remove all endpoints for a service
    void remove_service_endpoints(msomeip::ServiceId service_id,
                                  msomeip::InstanceId instance_id);

    // Get endpoints for a service
    std::vector<msomeip::Endpoint> get_endpoints(msomeip::ServiceId service_id,
                                                msomeip::InstanceId instance_id) const;

    // Get best endpoint (prefer reliable, then by use count)
    std::optional<msomeip::Endpoint> get_best_endpoint(msomeip::ServiceId service_id,
                                                       msomeip::InstanceId instance_id) const;

    // Get multicast endpoint for eventgroup
    std::optional<msomeip::Endpoint> get_multicast_endpoint(msomeip::ServiceId service_id,
                                                            msomeip::InstanceId instance_id,
                                                            msomeip::EventgroupId eventgroup_id) const;

    // Add multicast endpoint
    void add_multicast_endpoint(msomeip::ServiceId service_id,
                               msomeip::InstanceId instance_id,
                               msomeip::EventgroupId eventgroup_id,
                               const msomeip::Endpoint& multicast_endpoint);

    // Remove multicast endpoint
    void remove_multicast_endpoint(msomeip::ServiceId service_id,
                                  msomeip::InstanceId instance_id,
                                  msomeip::EventgroupId eventgroup_id);

    // Increment/decrement use count
    void increment_use_count(const msomeip::Endpoint& endpoint);
    void decrement_use_count(const msomeip::Endpoint& endpoint);

    // Clear all endpoints
    void clear();

    // Get all services with endpoints
    std::vector<std::pair<msomeip::ServiceId, msomeip::InstanceId>> get_all_services() const;

private:
    mutable std::mutex mutex_;

    // Key: (service_id, instance_id)
    // Value: list of endpoints
    std::map<std::pair<msomeip::ServiceId, msomeip::InstanceId>,
             std::vector<EndpointInfo>> endpoints_;

    // Key: (service_id, instance_id, eventgroup_id)
    // Value: multicast endpoint
    std::map<std::tuple<msomeip::ServiceId, msomeip::InstanceId, msomeip::EventgroupId>,
             msomeip::Endpoint> multicast_endpoints_;
};

}  // namespace mrouting
}  // namespace moss
