#pragma once

#include <string>
#include <vector>
#include <cstdint>

namespace moss {
namespace mrouting {

struct ServiceConfig {
    std::string name;
    uint16_t service_id;
    uint16_t instance_id;
    bool allow_remote;
};

struct NetworkConfig {
    bool enable_remote = false;
    std::string multicast_address = "239.0.0.1";
    uint16_t multicast_port = 30490;
    uint16_t discovery_port = 30490;
};

struct RoutingConfig {
    // Heartbeat settings
    uint32_t heartbeat_interval_ms = 1000;
    uint8_t heartbeat_max_miss = 3;

    // Shared memory settings
    uint32_t shm_size = 65536;
    std::string shm_name = "moss_routing";

    // Network settings
    NetworkConfig network;

    // Service configurations
    std::vector<ServiceConfig> services;

    // Load from YAML file
    static bool load_from_file(const std::string& path, RoutingConfig& config);
};

} // namespace mrouting
} // namespace moss
