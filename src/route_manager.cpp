#include "mrouting/route_manager.h"
#include <iostream>
#include <cstring>
#include <sys/select.h>

namespace moss {
namespace mrouting {

RouteManager::RouteManager()
    : running_(false)
    , stop_requested_(false) {
}

RouteManager::~RouteManager() {
    stop();
}

bool RouteManager::init(const std::string& shm_name, size_t shm_size) {
    shm_name_ = shm_name;

    // Create shared memory server
    if (!shm_interface_.create_server(shm_name, shm_size)) {
        std::cerr << "Failed to create shared memory server: " << shm_name << std::endl;
        return false;
    }

    // Initialize SD handler
    sd_handler_.init(this);

    // Set up response callback
    sd_handler_.set_send_response_callback([this](const RouteResponse& rsp) {
        this->send_response_to_client(rsp);
    });

    // Set up route table callbacks
    route_table_.set_service_available_callback([this](const ServiceRegistryEntry& entry, bool available) {
        if (available) {
            this->broadcast_service_available(entry);
        } else {
            this->broadcast_service_unavailable(entry);
        }
    });

    return true;
}

bool RouteManager::start() {
    if (running_.load()) {
        return false;
    }

    running_ = true;
    stop_requested_ = false;

    worker_thread_ = std::thread(&RouteManager::worker_thread, this);

    return true;
}

void RouteManager::stop() {
    if (!running_.load()) {
        return;
    }

    stop_requested_ = true;
    running_ = false;

    if (worker_thread_.joinable()) {
        worker_thread_.join();
    }

    shm_interface_.close();
}

void RouteManager::worker_thread() {
    std::cout << "RouteManager worker thread started" << std::endl;

    while (!stop_requested_.load()) {
        // Wait for notification with timeout
        bool notified = shm_interface_.wait(100);

        if (stop_requested_.load()) {
            break;
        }

        if (notified) {
            shm_interface_.consume_notify();
            process_commands();
        }

        // Check TTL expiration periodically
        route_table_.check_ttl_expiration();
    }

    std::cout << "RouteManager worker thread stopped" << std::endl;
}

void RouteManager::process_commands() {
    // Process all available commands
    while (true) {
        auto cmd = shm_interface_.pop_command();
        if (!cmd) {
            break;
        }

        // Process command
        sd_handler_.process_command(*cmd);
    }

    // Update shared memory service registry
    auto services = route_table_.get_all_services();
    shm_interface_.update_service_registry(services);
}

void RouteManager::send_response_to_client(const RouteResponse& rsp) {
    shm_interface_.push_response(rsp);
}

bool RouteManager::register_service(const ServiceRegistryEntry& entry, uint32_t client_id) {
    // Add endpoints to endpoint manager
    for (const auto& ep : entry.endpoints) {
        endpoint_manager_.add_endpoint(entry.service_id, entry.instance_id, ep);
    }

    // Register in route table
    bool success = route_table_.register_service(entry, client_id);

    // Update shared memory registry
    auto services = route_table_.get_all_services();
    shm_interface_.update_service_registry(services);

    return success;
}

bool RouteManager::unregister_service(msomeip::ServiceId service_id, msomeip::InstanceId instance_id) {
    // Remove endpoints
    endpoint_manager_.remove_service_endpoints(service_id, instance_id);

    // Unregister from route table
    bool success = route_table_.unregister_service(service_id, instance_id);

    // Update shared memory registry
    auto services = route_table_.get_all_services();
    shm_interface_.update_service_registry(services);

    return success;
}

std::optional<ServiceRegistryEntry> RouteManager::find_service(
    msomeip::ServiceId service_id, msomeip::InstanceId instance_id) const {
    return route_table_.find_service(service_id, instance_id);
}

std::vector<ServiceRegistryEntry> RouteManager::find_services(
    msomeip::ServiceId service_id) const {
    return route_table_.find_services(service_id);
}

bool RouteManager::subscribe(const SubscriptionEntry& entry) {
    return route_table_.subscribe(entry);
}

bool RouteManager::unsubscribe(msomeip::ServiceId service_id,
                               msomeip::InstanceId instance_id,
                               msomeip::EventgroupId eventgroup_id) {
    return route_table_.unsubscribe(service_id, instance_id, eventgroup_id);
}

std::vector<msomeip::Endpoint> RouteManager::get_subscribers(
    msomeip::ServiceId service_id,
    msomeip::InstanceId instance_id,
    msomeip::EventgroupId eventgroup_id) const {
    return route_table_.get_subscribers(service_id, instance_id, eventgroup_id);
}

bool RouteManager::update_heartbeat(uint32_t client_id) {
    return route_table_.update_heartbeat(client_id);
}

void RouteManager::broadcast_service_available(const ServiceRegistryEntry& entry) {
    // When a service becomes available, build and send SERVICE_AVAILABLE response
    // to all listening clients (via response queue)
    RouteResponse rsp;
    rsp.header.sequence = shm_interface_.get_next_sequence();
    rsp.header.type = RouteResponseType::SERVICE_AVAILABLE;

    ServiceAvailablePayload payload;
    payload.service_id = entry.service_id;
    payload.instance_id = entry.instance_id;
    payload.major_version = entry.major_version;
    payload.minor_version = entry.minor_version;
    payload.endpoints = entry.endpoints;

    rsp.payload = payload.serialize();
    rsp.header.payload_length = static_cast<uint32_t>(rsp.payload.size());

    shm_interface_.push_response(rsp);
}

void RouteManager::broadcast_service_unavailable(const ServiceRegistryEntry& entry) {
    // When a service becomes unavailable
    RouteResponse rsp;
    rsp.header.sequence = shm_interface_.get_next_sequence();
    rsp.header.type = RouteResponseType::SERVICE_UNAVAILABLE;

    ServiceAvailablePayload payload;
    payload.service_id = entry.service_id;
    payload.instance_id = entry.instance_id;
    payload.major_version = entry.major_version;
    payload.minor_version = entry.minor_version;
    payload.endpoints = entry.endpoints;

    rsp.payload = payload.serialize();
    rsp.header.payload_length = static_cast<uint32_t>(rsp.payload.size());

    shm_interface_.push_response(rsp);
}

}  // namespace mrouting
}  // namespace moss
