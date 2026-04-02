#pragma once

#include "msomeip/types.h"
#include <chrono>
#include <vector>
#include <map>
#include <mutex>
#include <atomic>

namespace moss {
namespace mrouting {

constexpr uint32_t ROUTING_MAGIC = 0x4D525450; // "MRTP"
constexpr uint16_t ROUTING_VERSION = 0x0100;
constexpr size_t DEFAULT_SHM_SIZE = 65536;

// Command types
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

// Response types
enum class RouteResponseType : uint8_t {
    SERVICE_AVAILABLE = 0x10,
    SERVICE_UNAVAILABLE = 0x11,
    SUBSCRIPTION_ACK = 0x12,
    SUBSCRIPTION_NACK = 0x13,
    LOOKUP_RESULT = 0x14,
    ERROR = 0x1F,
};

// Route command header
struct RouteCommandHeader {
    uint32_t sequence;
    uint16_t client_id;
    RouteCommandType type;
    uint32_t payload_length;
};

// Route response header
struct RouteResponseHeader {
    uint32_t sequence;
    RouteResponseType type;
    uint32_t payload_length;
};

// Service registry entry
struct ServiceRegistryEntry {
    msomeip::ServiceId service_id;
    msomeip::InstanceId instance_id;
    msomeip::MajorVersion major_version;
    msomeip::MinorVersion minor_version;
    uint32_t ttl;
    bool is_local;
    std::vector<msomeip::Endpoint> endpoints;
};

// Subscription entry
struct SubscriptionEntry {
    msomeip::ServiceId service_id;
    msomeip::InstanceId instance_id;
    msomeip::EventgroupId eventgroup_id;
    msomeip::MajorVersion major_version;
    std::vector<msomeip::Endpoint> subscribers;
    uint32_t ttl;
};

// Shared memory header
struct ShmHeader {
    uint32_t magic;
    uint16_t version;
    uint16_t flags;
    uint32_t command_queue_offset;
    uint32_t command_queue_size;
    uint32_t response_queue_offset;
    uint32_t response_queue_size;
    uint32_t service_registry_offset;
    uint32_t service_registry_size;
    uint32_t client_count;
    uint8_t reserved[32];
};

// Command queue entry (stored in shared memory)
struct ShmCommandQueue {
    uint32_t count;
    uint32_t read_index;
    uint32_t write_index;
    uint32_t capacity;
    // Commands follow here
};

// Response queue entry (stored in shared memory)
struct ShmResponseQueue {
    uint32_t count;
    uint32_t read_index;
    uint32_t write_index;
    uint32_t capacity;
    // Responses follow here
};

// Service registry (stored in shared memory)
struct ShmServiceRegistry {
    uint32_t count;
    // ServiceRegistryEntry entries follow here
};

}  // namespace mrouting
}  // namespace moss
