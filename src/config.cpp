#include "mrouting/config.h"

#include <fstream>
#include <sstream>
#include <iostream>

// Simple YAML parser (minimal implementation without yaml-cpp dependency)
// For production, consider using yaml-cpp library

namespace moss {
namespace mrouting {

namespace {

std::string trim(const std::string& str) {
    size_t start = str.find_first_not_of(" \t\r\n");
    if (start == std::string::npos) return "";
    size_t end = str.find_last_not_of(" \t\r\n");
    return str.substr(start, end - start + 1);
}

std::string extract_string(const std::string& value) {
    std::string v = trim(value);
    // Remove quotes if present
    if (v.size() >= 2 && v.front() == '"' && v.back() == '"') {
        return v.substr(1, v.size() - 2);
    }
    return v;
}

int extract_int(const std::string& value) {
    std::string v = trim(value);
    // Handle hex format (0x...)
    if (v.size() > 2 && v[0] == '0' && (v[1] == 'x' || v[1] == 'X')) {
        return std::stoi(v, nullptr, 16);
    }
    return std::stoi(v);
}

bool extract_bool(const std::string& value) {
    std::string v = trim(value);
    return v == "true" || v == "yes" || v == "1";
}

} // namespace

bool RoutingConfig::load_from_file(const std::string& path, RoutingConfig& config) {
    std::ifstream file(path);
    if (!file.is_open()) {
        std::cerr << "Failed to open config file: " << path << std::endl;
        return false;
    }

    std::string line;
    std::string current_section;
    bool in_services = false;
    ServiceConfig current_service;
    int indent_level = 0;

    while (std::getline(file, line)) {
        std::string trimmed = trim(line);

        // Skip empty lines and comments
        if (trimmed.empty() || trimmed[0] == '#') continue;

        // Calculate indent level
        size_t first_non_space = line.find_first_not_of(" \t");
        int current_indent = (first_non_space == std::string::npos) ? 0 : first_non_space / 2;

        // Handle section headers
        if (trimmed.back() == ':') {
            std::string section = trimmed.substr(0, trimmed.size() - 1);
            current_section = trim(section);

            if (current_section == "services") {
                in_services = true;
            } else if (current_section == "routing") {
                in_services = false;
            } else if (current_section == "network") {
                in_services = false;
            }
            continue;
        }

        // Parse key-value pairs
        size_t colon_pos = trimmed.find(':');
        if (colon_pos == std::string::npos) continue;

        std::string key = trim(trimmed.substr(0, colon_pos));
        std::string value = trimmed.substr(colon_pos + 1);

        if (current_section == "routing") {
            if (key == "heartbeat_interval_ms") {
                config.heartbeat_interval_ms = extract_int(value);
            } else if (key == "heartbeat_max_miss") {
                config.heartbeat_max_miss = static_cast<uint8_t>(extract_int(value));
            } else if (key == "shm_size") {
                config.shm_size = extract_int(value);
            } else if (key == "shm_name") {
                config.shm_name = extract_string(value);
            }
        } else if (current_section == "network") {
            if (key == "enable_remote") {
                config.network.enable_remote = extract_bool(value);
            } else if (key == "multicast_address") {
                config.network.multicast_address = extract_string(value);
            } else if (key == "multicast_port") {
                config.network.multicast_port = static_cast<uint16_t>(extract_int(value));
            } else if (key == "discovery_port") {
                config.network.discovery_port = static_cast<uint16_t>(extract_int(value));
            }
        } else if (in_services && current_indent > 0) {
            // Parse service config
            if (key == "name") {
                if (!current_service.name.empty()) {
                    config.services.push_back(current_service);
                }
                current_service = ServiceConfig();
                current_service.name = extract_string(value);
            } else if (key == "service_id") {
                current_service.service_id = static_cast<uint16_t>(extract_int(value));
            } else if (key == "instance_id") {
                current_service.instance_id = static_cast<uint16_t>(extract_int(value));
            } else if (key == "allow_remote") {
                current_service.allow_remote = extract_bool(value);
            }
        }
    }

    // Add last service if any
    if (in_services && !current_service.name.empty()) {
        config.services.push_back(current_service);
    }

    return true;
}

} // namespace mrouting
} // namespace moss
