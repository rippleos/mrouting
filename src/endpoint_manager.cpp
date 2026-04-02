#include "mrouting/endpoint_manager.h"
#include <algorithm>

namespace moss {
namespace mrouting {

void EndpointManager::add_endpoint(msomeip::ServiceId service_id,
                                    msomeip::InstanceId instance_id,
                                    const msomeip::Endpoint& endpoint) {
    std::lock_guard<std::mutex> lock(mutex_);

    auto key = std::make_pair(service_id, instance_id);
    auto& endpoints = endpoints_[key];

    // Check if endpoint already exists
    for (auto& info : endpoints) {
        if (info.endpoint == endpoint) {
            return;
        }
    }

    EndpointInfo info;
    info.endpoint = endpoint;
    info.service_id = service_id;
    info.instance_id = instance_id;
    info.is_reliable = (endpoint.protocol == msomeip::IpProtocol::TCP);
    info.use_count = 0;

    endpoints.push_back(info);
}

void EndpointManager::remove_endpoint(msomeip::ServiceId service_id,
                                      msomeip::InstanceId instance_id,
                                      const msomeip::Endpoint& endpoint) {
    std::lock_guard<std::mutex> lock(mutex_);

    auto key = std::make_pair(service_id, instance_id);
    auto it = endpoints_.find(key);
    if (it == endpoints_.end()) {
        return;
    }

    auto& endpoints = it->second;
    endpoints.erase(
        std::remove_if(endpoints.begin(), endpoints.end(),
            [&endpoint](const EndpointInfo& info) {
                return info.endpoint == endpoint;
            }),
        endpoints.end()
    );

    if (endpoints.empty()) {
        endpoints_.erase(it);
    }
}

void EndpointManager::remove_service_endpoints(msomeip::ServiceId service_id,
                                               msomeip::InstanceId instance_id) {
    std::lock_guard<std::mutex> lock(mutex_);

    auto key = std::make_pair(service_id, instance_id);
    endpoints_.erase(key);
}

std::vector<msomeip::Endpoint> EndpointManager::get_endpoints(
    msomeip::ServiceId service_id,
    msomeip::InstanceId instance_id) const {
    std::lock_guard<std::mutex> lock(mutex_);

    auto key = std::make_pair(service_id, instance_id);
    auto it = endpoints_.find(key);
    if (it == endpoints_.end()) {
        return {};
    }

    std::vector<msomeip::Endpoint> result;
    for (const auto& info : it->second) {
        result.push_back(info.endpoint);
    }

    return result;
}

std::optional<msomeip::Endpoint> EndpointManager::get_best_endpoint(
    msomeip::ServiceId service_id,
    msomeip::InstanceId instance_id) const {
    std::lock_guard<std::mutex> lock(mutex_);

    auto key = std::make_pair(service_id, instance_id);
    auto it = endpoints_.find(key);
    if (it == endpoints_.end() || it->second.empty()) {
        return std::nullopt;
    }

    // Prefer reliable endpoint, then by use count (least used first)
    const EndpointInfo* best = nullptr;
    for (const auto& info : it->second) {
        if (best == nullptr) {
            best = &info;
        } else if (info.is_reliable && !best->is_reliable) {
            best = &info;
        } else if (info.is_reliable == best->is_reliable && info.use_count < best->use_count) {
            best = &info;
        }
    }

    return best ? std::optional<msomeip::Endpoint>(best->endpoint) : std::nullopt;
}

std::optional<msomeip::Endpoint> EndpointManager::get_multicast_endpoint(
    msomeip::ServiceId service_id,
    msomeip::InstanceId instance_id,
    msomeip::EventgroupId eventgroup_id) const {
    std::lock_guard<std::mutex> lock(mutex_);

    auto key = std::make_tuple(service_id, instance_id, eventgroup_id);
    auto it = multicast_endpoints_.find(key);
    if (it == multicast_endpoints_.end()) {
        return std::nullopt;
    }

    return it->second;
}

void EndpointManager::add_multicast_endpoint(
    msomeip::ServiceId service_id,
    msomeip::InstanceId instance_id,
    msomeip::EventgroupId eventgroup_id,
    const msomeip::Endpoint& multicast_endpoint) {
    std::lock_guard<std::mutex> lock(mutex_);

    auto key = std::make_tuple(service_id, instance_id, eventgroup_id);
    multicast_endpoints_[key] = multicast_endpoint;
}

void EndpointManager::remove_multicast_endpoint(
    msomeip::ServiceId service_id,
    msomeip::InstanceId instance_id,
    msomeip::EventgroupId eventgroup_id) {
    std::lock_guard<std::mutex> lock(mutex_);

    auto key = std::make_tuple(service_id, instance_id, eventgroup_id);
    multicast_endpoints_.erase(key);
}

void EndpointManager::increment_use_count(const msomeip::Endpoint& endpoint) {
    std::lock_guard<std::mutex> lock(mutex_);

    for (auto& pair : endpoints_) {
        for (auto& info : pair.second) {
            if (info.endpoint == endpoint) {
                info.use_count++;
                return;
            }
        }
    }
}

void EndpointManager::decrement_use_count(const msomeip::Endpoint& endpoint) {
    std::lock_guard<std::mutex> lock(mutex_);

    for (auto& pair : endpoints_) {
        for (auto& info : pair.second) {
            if (info.endpoint == endpoint) {
                if (info.use_count > 0) {
                    info.use_count--;
                }
                return;
            }
        }
    }
}

void EndpointManager::clear() {
    std::lock_guard<std::mutex> lock(mutex_);
    endpoints_.clear();
    multicast_endpoints_.clear();
}

std::vector<std::pair<msomeip::ServiceId, msomeip::InstanceId>>
EndpointManager::get_all_services() const {
    std::lock_guard<std::mutex> lock(mutex_);

    std::vector<std::pair<msomeip::ServiceId, msomeip::InstanceId>> result;
    for (const auto& pair : endpoints_) {
        result.push_back(pair.first);
    }

    return result;
}

}  // namespace mrouting
}  // namespace moss
