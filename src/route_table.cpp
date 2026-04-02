#include "mrouting/route_table.h"
#include <algorithm>

namespace moss {
namespace mrouting {

bool RouteTable::register_service(const ServiceRegistryEntry& entry, uint32_t client_id) {
    std::lock_guard<std::mutex> lock(services_mutex_);

    msomeip::ServiceIdTuple key{entry.service_id, entry.instance_id};
    auto now = std::chrono::steady_clock::now();

    bool is_new = (services_.find(key) == services_.end());

    RouteEntry route_entry;
    route_entry.service_id = key;
    route_entry.major_version = entry.major_version;
    route_entry.minor_version = entry.minor_version;
    route_entry.endpoints = entry.endpoints;
    route_entry.is_local = entry.is_local;
    route_entry.client_id = client_id;

    if (entry.ttl > 0 && entry.ttl != 0xFFFFFF) {
        route_entry.ttl_expire = now + std::chrono::milliseconds(entry.ttl * DEFAULT_TTL_MULTIPLIER);
    } else {
        // Infinite TTL
        route_entry.ttl_expire = std::chrono::steady_clock::time_point::max();
    }

    services_[key] = route_entry;

    if (service_available_callback_ && !is_new) {
        ServiceRegistryEntry cb_entry = entry;
        service_available_callback_(cb_entry, true);
    }

    return true;
}

bool RouteTable::unregister_service(msomeip::ServiceId service_id, msomeip::InstanceId instance_id) {
    std::lock_guard<std::mutex> lock(services_mutex_);

    msomeip::ServiceIdTuple key{service_id, instance_id};
    auto it = services_.find(key);
    if (it == services_.end()) {
        return false;
    }

    ServiceRegistryEntry entry;
    entry.service_id = service_id;
    entry.instance_id = instance_id;
    entry.major_version = it->second.major_version;
    entry.minor_version = it->second.minor_version;
    entry.endpoints = it->second.endpoints;
    entry.is_local = it->second.is_local;
    entry.ttl = 0;

    services_.erase(it);

    if (service_available_callback_) {
        service_available_callback_(entry, false);
    }

    return true;
}

bool RouteTable::unregister_client_services(uint32_t client_id) {
    std::lock_guard<std::mutex> lock(services_mutex_);

    std::vector<msomeip::ServiceIdTuple> to_remove;
    for (const auto& pair : services_) {
        if (pair.second.client_id == client_id) {
            to_remove.push_back(pair.first);
        }
    }

    for (const auto& key : to_remove) {
        auto it = services_.find(key);
        if (it != services_.end()) {
            ServiceRegistryEntry entry;
            entry.service_id = key.service;
            entry.instance_id = key.instance;
            entry.major_version = it->second.major_version;
            entry.minor_version = it->second.minor_version;
            entry.ttl = 0;

            services_.erase(it);

            if (service_available_callback_) {
                service_available_callback_(entry, false);
            }
        }
    }

    return true;
}

std::optional<ServiceRegistryEntry> RouteTable::find_service(
    msomeip::ServiceId service_id, msomeip::InstanceId instance_id) const {
    std::lock_guard<std::mutex> lock(services_mutex_);

    msomeip::ServiceIdTuple key{service_id, instance_id};
    auto it = services_.find(key);
    if (it == services_.end()) {
        return std::nullopt;
    }

    ServiceRegistryEntry entry;
    entry.service_id = it->first.service;
    entry.instance_id = it->first.instance;
    entry.major_version = it->second.major_version;
    entry.minor_version = it->second.minor_version;
    entry.endpoints = it->second.endpoints;
    entry.is_local = it->second.is_local;
    entry.ttl = 0;

    return entry;
}

std::vector<ServiceRegistryEntry> RouteTable::find_services(
    msomeip::ServiceId service_id) const {
    std::lock_guard<std::mutex> lock(services_mutex_);

    std::vector<ServiceRegistryEntry> result;
    for (const auto& pair : services_) {
        if (pair.first.service == service_id) {
            ServiceRegistryEntry entry;
            entry.service_id = pair.first.service;
            entry.instance_id = pair.first.instance;
            entry.major_version = pair.second.major_version;
            entry.minor_version = pair.second.minor_version;
            entry.endpoints = pair.second.endpoints;
            entry.is_local = pair.second.is_local;
            entry.ttl = 0;
            result.push_back(entry);
        }
    }

    return result;
}

bool RouteTable::subscribe(const SubscriptionEntry& entry) {
    std::lock_guard<std::mutex> lock(subscriptions_mutex_);

    auto key = std::make_tuple(entry.service_id, entry.instance_id, entry.eventgroup_id);
    auto now = std::chrono::steady_clock::now();

    SubscriptionRouteEntry route_entry;
    route_entry.service_id = {entry.service_id, entry.instance_id};
    route_entry.eventgroup_id = entry.eventgroup_id;
    route_entry.major_version = entry.major_version;
    route_entry.subscribers = entry.subscribers;
    route_entry.ttl_expire = now + std::chrono::milliseconds(entry.ttl * DEFAULT_TTL_MULTIPLIER);

    auto result = subscriptions_.insert(std::make_pair(key, route_entry));
    if (!result.second) {
        // Already exists, update subscribers
        result.first->second.subscribers = entry.subscribers;
        result.first->second.ttl_expire = route_entry.ttl_expire;
    }

    if (subscription_callback_) {
        subscription_callback_(route_entry, true);
    }

    return true;
}

bool RouteTable::unsubscribe(msomeip::ServiceId service_id,
                             msomeip::InstanceId instance_id,
                             msomeip::EventgroupId eventgroup_id) {
    std::lock_guard<std::mutex> lock(subscriptions_mutex_);

    auto key = std::make_tuple(service_id, instance_id, eventgroup_id);
    auto it = subscriptions_.find(key);
    if (it == subscriptions_.end()) {
        return false;
    }

    SubscriptionRouteEntry entry = it->second;
    subscriptions_.erase(it);

    if (subscription_callback_) {
        subscription_callback_(entry, false);
    }

    return true;
}

bool RouteTable::unsubscribe_client(uint32_t client_id) {
    // Note: client_id would need to be tracked in subscription entries
    // For now, this is a placeholder - actual implementation would need
    // to track which client made which subscription
    std::lock_guard<std::mutex> lock(subscriptions_mutex_);

    // Remove all subscriptions for now
    std::vector<decltype(subscriptions_)::key_type> to_remove;
    for (const auto& pair : subscriptions_) {
        to_remove.push_back(pair.first);
    }

    for (const auto& key : to_remove) {
        subscriptions_.erase(key);
    }

    return true;
}

std::vector<msomeip::Endpoint> RouteTable::get_subscribers(
    msomeip::ServiceId service_id,
    msomeip::InstanceId instance_id,
    msomeip::EventgroupId eventgroup_id) const {
    std::lock_guard<std::mutex> lock(subscriptions_mutex_);

    auto key = std::make_tuple(service_id, instance_id, eventgroup_id);
    auto it = subscriptions_.find(key);
    if (it == subscriptions_.end()) {
        return {};
    }

    return it->second.subscribers;
}

void RouteTable::check_ttl_expiration() {
    auto now = std::chrono::steady_clock::now();

    // Check services
    {
        std::lock_guard<std::mutex> lock(services_mutex_);
        std::vector<msomeip::ServiceIdTuple> to_remove;

        for (const auto& pair : services_) {
            if (pair.second.ttl_expire != std::chrono::steady_clock::time_point::max() &&
                pair.second.ttl_expire < now) {
                to_remove.push_back(pair.first);
            }
        }

        for (const auto& key : to_remove) {
            auto it = services_.find(key);
            if (it != services_.end()) {
                ServiceRegistryEntry entry;
                entry.service_id = key.service;
                entry.instance_id = key.instance;
                entry.major_version = it->second.major_version;
                entry.minor_version = it->second.minor_version;
                entry.ttl = 0;

                services_.erase(it);

                if (service_available_callback_) {
                    service_available_callback_(entry, false);
                }
            }
        }
    }

    // Check subscriptions
    {
        std::lock_guard<std::mutex> lock(subscriptions_mutex_);
        std::vector<decltype(subscriptions_)::key_type> to_remove;

        for (const auto& pair : subscriptions_) {
            if (pair.second.ttl_expire < now) {
                to_remove.push_back(pair.first);
            }
        }

        for (const auto& key : to_remove) {
            subscriptions_.erase(key);
        }
    }
}

std::vector<ServiceRegistryEntry> RouteTable::get_expired_services() {
    std::lock_guard<std::mutex> lock(services_mutex_);
    std::vector<ServiceRegistryEntry> result;

    auto now = std::chrono::steady_clock::now();
    for (const auto& pair : services_) {
        if (pair.second.ttl_expire != std::chrono::steady_clock::time_point::max() &&
            pair.second.ttl_expire < now) {
            ServiceRegistryEntry entry;
            entry.service_id = pair.first.service;
            entry.instance_id = pair.first.instance;
            entry.major_version = pair.second.major_version;
            entry.minor_version = pair.second.minor_version;
            entry.ttl = 0;
            result.push_back(entry);
        }
    }

    return result;
}

std::vector<std::pair<msomeip::ServiceIdTuple, msomeip::EventgroupId>>
RouteTable::get_expired_subscriptions() {
    std::lock_guard<std::mutex> lock(subscriptions_mutex_);
    std::vector<std::pair<msomeip::ServiceIdTuple, msomeip::EventgroupId>> result;

    auto now = std::chrono::steady_clock::now();
    for (const auto& pair : subscriptions_) {
        if (pair.second.ttl_expire < now) {
            result.push_back(std::make_pair(pair.second.service_id, pair.second.eventgroup_id));
        }
    }

    return result;
}

bool RouteTable::update_heartbeat(uint32_t client_id) {
    std::lock_guard<std::mutex> lock(clients_mutex_);

    auto now = std::chrono::steady_clock::now();
    auto it = clients_.find(client_id);
    if (it == clients_.end()) {
        ClientInfo info;
        info.client_id = client_id;
        info.last_heartbeat = now;
        info.missed_heartbeats = 0;
        clients_[client_id] = info;
    } else {
        it->second.last_heartbeat = now;
        it->second.missed_heartbeats = 0;
    }

    return true;
}

std::vector<uint32_t> RouteTable::get_dead_clients(uint8_t max_missed) {
    std::lock_guard<std::mutex> lock(clients_mutex_);
    std::vector<uint32_t> result;

    auto now = std::chrono::steady_clock::now();
    for (const auto& pair : clients_) {
        if (pair.second.missed_heartbeats >= max_missed) {
            result.push_back(pair.first);
        }
    }

    return result;
}

std::vector<ServiceRegistryEntry> RouteTable::get_all_services() const {
    std::lock_guard<std::mutex> lock(services_mutex_);
    std::vector<ServiceRegistryEntry> result;

    for (const auto& pair : services_) {
        ServiceRegistryEntry entry;
        entry.service_id = pair.first.service;
        entry.instance_id = pair.first.instance;
        entry.major_version = pair.second.major_version;
        entry.minor_version = pair.second.minor_version;
        entry.endpoints = pair.second.endpoints;
        entry.is_local = pair.second.is_local;
        entry.ttl = 0;
        result.push_back(entry);
    }

    return result;
}

std::vector<SubscriptionRouteEntry> RouteTable::get_all_subscriptions() const {
    std::lock_guard<std::mutex> lock(subscriptions_mutex_);
    std::vector<SubscriptionRouteEntry> result;

    for (const auto& pair : subscriptions_) {
        result.push_back(pair.second);
    }

    return result;
}

void RouteTable::clear() {
    {
        std::lock_guard<std::mutex> lock(services_mutex_);
        services_.clear();
    }
    {
        std::lock_guard<std::mutex> lock(subscriptions_mutex_);
        subscriptions_.clear();
    }
    {
        std::lock_guard<std::mutex> lock(clients_mutex_);
        clients_.clear();
    }
}

void RouteTable::set_service_available_callback(
    std::function<void(ServiceRegistryEntry, bool)> callback) {
    std::lock_guard<std::mutex> lock(services_mutex_);
    service_available_callback_ = callback;
}

void RouteTable::set_subscription_callback(
    std::function<void(SubscriptionRouteEntry, bool)> callback) {
    std::lock_guard<std::mutex> lock(subscriptions_mutex_);
    subscription_callback_ = callback;
}

}  // namespace mrouting
}  // namespace moss
