#pragma once

#include "types.h"
#include <vector>
#include <cstdint>
#include <optional>

namespace moss {
namespace mrouting {

// Serialized command message
struct RouteCommand {
    RouteCommandHeader header;
    std::vector<uint8_t> payload;

    // Serialize the entire command (header + payload)
    std::vector<uint8_t> serialize() const;

    // Deserialize from buffer
    static std::optional<RouteCommand> deserialize(const uint8_t* data, size_t length);
};

// Serialized response message
struct RouteResponse {
    RouteResponseHeader header;
    std::vector<uint8_t> payload;

    // Serialize the entire response (header + payload)
    std::vector<uint8_t> serialize() const;

    // Deserialize from buffer
    static std::optional<RouteResponse> deserialize(const uint8_t* data, size_t length);
};

// Payload builders for different command types

// REGISTER_SERVICE payload
struct RegisterServicePayload {
    msomeip::ServiceId service_id;
    msomeip::InstanceId instance_id;
    msomeip::MajorVersion major_version;
    msomeip::MinorVersion minor_version;
    uint32_t ttl;
    std::vector<msomeip::Endpoint> endpoints;

    std::vector<uint8_t> serialize() const;
    static std::optional<RegisterServicePayload> deserialize(const uint8_t* data, size_t length);
};

// UNREGISTER_SERVICE payload
struct UnregisterServicePayload {
    msomeip::ServiceId service_id;
    msomeip::InstanceId instance_id;

    std::vector<uint8_t> serialize() const;
    static std::optional<UnregisterServicePayload> deserialize(const uint8_t* data, size_t length);
};

// FIND_SERVICE payload
struct FindServicePayload {
    msomeip::ServiceId service_id;
    msomeip::InstanceId instance_id;

    std::vector<uint8_t> serialize() const;
    static std::optional<FindServicePayload> deserialize(const uint8_t* data, size_t length);
};

// SUBSCRIBE payload
struct SubscribePayload {
    msomeip::ServiceId service_id;
    msomeip::InstanceId instance_id;
    msomeip::EventgroupId eventgroup_id;
    msomeip::MajorVersion major_version;
    std::vector<msomeip::Endpoint> subscriber_endpoints;

    std::vector<uint8_t> serialize() const;
    static std::optional<SubscribePayload> deserialize(const uint8_t* data, size_t length);
};

// UNSUBSCRIBE payload
struct UnsubscribePayload {
    msomeip::ServiceId service_id;
    msomeip::InstanceId instance_id;
    msomeip::EventgroupId eventgroup_id;

    std::vector<uint8_t> serialize() const;
    static std::optional<UnsubscribePayload> deserialize(const uint8_t* data, size_t length);
};

// LOOKUP_SERVICE payload
struct LookupServicePayload {
    msomeip::ServiceId service_id;
    msomeip::InstanceId instance_id;

    std::vector<uint8_t> serialize() const;
    static std::optional<LookupServicePayload> deserialize(const uint8_t* data, size_t length);
};

// LOOKUP_SUBSCRIBERS payload
struct LookupSubscribersPayload {
    msomeip::ServiceId service_id;
    msomeip::InstanceId instance_id;
    msomeip::EventgroupId eventgroup_id;

    std::vector<uint8_t> serialize() const;
    static std::optional<LookupSubscribersPayload> deserialize(const uint8_t* data, size_t length);
};

// HEARTBEAT payload
struct HeartbeatPayload {
    uint32_t client_id;
    uint32_t reserved;

    std::vector<uint8_t> serialize() const;
    static std::optional<HeartbeatPayload> deserialize(const uint8_t* data, size_t length);
};

// Response payloads

// SERVICE_AVAILABLE/SERVICE_UNAVAILABLE payload
struct ServiceAvailablePayload {
    msomeip::ServiceId service_id;
    msomeip::InstanceId instance_id;
    msomeip::MajorVersion major_version;
    msomeip::MinorVersion minor_version;
    std::vector<msomeip::Endpoint> endpoints;

    std::vector<uint8_t> serialize() const;
    static std::optional<ServiceAvailablePayload> deserialize(const uint8_t* data, size_t length);
};

// SUBSCRIPTION_ACK/SUBSCRIPTION_NACK payload
struct SubscriptionAckPayload {
    msomeip::ServiceId service_id;
    msomeip::InstanceId instance_id;
    msomeip::EventgroupId eventgroup_id;
    bool acknowledged;

    std::vector<uint8_t> serialize() const;
    static std::optional<SubscriptionAckPayload> deserialize(const uint8_t* data, size_t length);
};

// LOOKUP_RESULT payload
struct LookupResultPayload {
    std::vector<ServiceRegistryEntry> services;

    std::vector<uint8_t> serialize() const;
    static std::optional<LookupResultPayload> deserialize(const uint8_t* data, size_t length);
};

// ERROR payload
struct ErrorPayload {
    uint8_t error_code;
    uint8_t reserved[3];

    std::vector<uint8_t> serialize() const;
    static std::optional<ErrorPayload> deserialize(const uint8_t* data, size_t length);
};

}  // namespace mrouting
}  // namespace moss
