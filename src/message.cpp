#include "mrouting/message.h"
#include <cstring>
#include <arpa/inet.h>

namespace moss {
namespace mrouting {

// ============================================================================
// RouteCommand
// ============================================================================

std::vector<uint8_t> RouteCommand::serialize() const {
    std::vector<uint8_t> result;

    // Serialize header
    uint32_t seq = htonl(header.sequence);
    result.insert(result.end(),
                  reinterpret_cast<const uint8_t*>(&seq),
                  reinterpret_cast<const uint8_t*>(&seq) + sizeof(seq));

    uint16_t client = htons(header.client_id);
    result.insert(result.end(),
                  reinterpret_cast<const uint8_t*>(&client),
                  reinterpret_cast<const uint8_t*>(&client) + sizeof(client));

    result.push_back(static_cast<uint8_t>(header.type));

    uint32_t payload_len = htonl(header.payload_length);
    result.insert(result.end(),
                  reinterpret_cast<const uint8_t*>(&payload_len),
                  reinterpret_cast<const uint8_t*>(&payload_len) + sizeof(payload_len));

    // Append payload
    result.insert(result.end(), payload.begin(), payload.end());

    return result;
}

std::optional<RouteCommand> RouteCommand::deserialize(const uint8_t* data, size_t length) {
    constexpr size_t HEADER_SIZE = 4 + 2 + 1 + 4; // sequence + client_id + type + payload_length

    if (length < HEADER_SIZE) {
        return std::nullopt;
    }

    RouteCommand cmd;
    size_t offset = 0;

    std::memcpy(&cmd.header.sequence, data + offset, 4);
    cmd.header.sequence = ntohl(cmd.header.sequence);
    offset += 4;

    std::memcpy(&cmd.header.client_id, data + offset, 2);
    cmd.header.client_id = ntohs(cmd.header.client_id);
    offset += 2;

    cmd.header.type = static_cast<RouteCommandType>(data[offset]);
    offset += 1;

    std::memcpy(&cmd.header.payload_length, data + offset, 4);
    cmd.header.payload_length = ntohl(cmd.header.payload_length);
    offset += 4;

    if (cmd.header.payload_length > 0 && offset + cmd.header.payload_length <= length) {
        cmd.payload.assign(data + offset, data + offset + cmd.header.payload_length);
    }

    return cmd;
}

// ============================================================================
// RouteResponse
// ============================================================================

std::vector<uint8_t> RouteResponse::serialize() const {
    std::vector<uint8_t> result;

    // Serialize header
    uint32_t seq = htonl(header.sequence);
    result.insert(result.end(),
                  reinterpret_cast<const uint8_t*>(&seq),
                  reinterpret_cast<const uint8_t*>(&seq) + sizeof(seq));

    result.push_back(static_cast<uint8_t>(header.type));

    uint32_t payload_len = htonl(header.payload_length);
    result.insert(result.end(),
                  reinterpret_cast<const uint8_t*>(&payload_len),
                  reinterpret_cast<const uint8_t*>(&payload_len) + sizeof(payload_len));

    // Append payload
    result.insert(result.end(), payload.begin(), payload.end());

    return result;
}

std::optional<RouteResponse> RouteResponse::deserialize(const uint8_t* data, size_t length) {
    constexpr size_t HEADER_SIZE = 4 + 1 + 4; // sequence + type + payload_length

    if (length < HEADER_SIZE) {
        return std::nullopt;
    }

    RouteResponse rsp;
    size_t offset = 0;

    std::memcpy(&rsp.header.sequence, data + offset, 4);
    rsp.header.sequence = ntohl(rsp.header.sequence);
    offset += 4;

    rsp.header.type = static_cast<RouteResponseType>(data[offset]);
    offset += 1;

    std::memcpy(&rsp.header.payload_length, data + offset, 4);
    rsp.header.payload_length = ntohl(rsp.header.payload_length);
    offset += 4;

    if (rsp.header.payload_length > 0 && offset + rsp.header.payload_length <= length) {
        rsp.payload.assign(data + offset, data + offset + rsp.header.payload_length);
    }

    return rsp;
}

// ============================================================================
// RegisterServicePayload
// ============================================================================

std::vector<uint8_t> RegisterServicePayload::serialize() const {
    std::vector<uint8_t> result;

    // Service ID
    uint16_t svc_id = htons(service_id);
    result.insert(result.end(),
                  reinterpret_cast<const uint8_t*>(&svc_id),
                  reinterpret_cast<const uint8_t*>(&svc_id) + sizeof(svc_id));

    // Instance ID
    uint16_t inst_id = htons(instance_id);
    result.insert(result.end(),
                  reinterpret_cast<const uint8_t*>(&inst_id),
                  reinterpret_cast<const uint8_t*>(&inst_id) + sizeof(inst_id));

    // Major version
    result.push_back(major_version);

    // Minor version
    uint32_t minor = htonl(minor_version);
    result.insert(result.end(),
                  reinterpret_cast<const uint8_t*>(&minor),
                  reinterpret_cast<const uint8_t*>(&minor) + sizeof(minor));

    // TTL
    uint32_t ttl_val = htonl(ttl);
    result.insert(result.end(),
                  reinterpret_cast<const uint8_t*>(&ttl_val),
                  reinterpret_cast<const uint8_t*>(&ttl_val) + sizeof(ttl_val));

    // Endpoint count
    uint32_t ep_count = htonl(static_cast<uint32_t>(endpoints.size()));
    result.insert(result.end(),
                  reinterpret_cast<const uint8_t*>(&ep_count),
                  reinterpret_cast<const uint8_t*>(&ep_count) + sizeof(ep_count));

    // Endpoints
    for (const auto& ep : endpoints) {
        // Address length (1 byte) + address + port (2 bytes) + protocol (1 byte)
        uint8_t addr_len = static_cast<uint8_t>(ep.address.length());
        result.push_back(addr_len);
        result.insert(result.end(), ep.address.begin(), ep.address.end());

        uint16_t port = htons(ep.port);
        result.insert(result.end(),
                      reinterpret_cast<const uint8_t*>(&port),
                      reinterpret_cast<const uint8_t*>(&port) + sizeof(port));

        result.push_back(static_cast<uint8_t>(ep.protocol));
    }

    return result;
}

std::optional<RegisterServicePayload> RegisterServicePayload::deserialize(
    const uint8_t* data, size_t length) {
    if (length < 16) { // Minimum size: svc_id + inst_id + major + minor + ttl + ep_count
        return std::nullopt;
    }

    RegisterServicePayload payload;
    size_t offset = 0;

    std::memcpy(&payload.service_id, data + offset, 2);
    payload.service_id = ntohs(payload.service_id);
    offset += 2;

    std::memcpy(&payload.instance_id, data + offset, 2);
    payload.instance_id = ntohs(payload.instance_id);
    offset += 2;

    payload.major_version = data[offset];
    offset += 1;

    std::memcpy(&payload.minor_version, data + offset, 4);
    payload.minor_version = ntohl(payload.minor_version);
    offset += 4;

    std::memcpy(&payload.ttl, data + offset, 4);
    payload.ttl = ntohl(payload.ttl);
    offset += 4;

    uint32_t ep_count = 0;
    std::memcpy(&ep_count, data + offset, 4);
    ep_count = ntohl(ep_count);
    offset += 4;

    for (uint32_t i = 0; i < ep_count; ++i) {
        if (offset >= length) break;

        uint8_t addr_len = data[offset];
        offset += 1;

        if (offset + addr_len + 3 > length) break;

        msomeip::Endpoint ep;
        ep.address.assign(reinterpret_cast<const char*>(data + offset), addr_len);
        offset += addr_len;

        std::memcpy(&ep.port, data + offset, 2);
        ep.port = ntohs(ep.port);
        offset += 2;

        ep.protocol = static_cast<msomeip::IpProtocol>(data[offset]);
        offset += 1;

        payload.endpoints.push_back(ep);
    }

    return payload;
}

// ============================================================================
// UnregisterServicePayload
// ============================================================================

std::vector<uint8_t> UnregisterServicePayload::serialize() const {
    std::vector<uint8_t> result;

    uint16_t svc_id = htons(service_id);
    result.insert(result.end(),
                  reinterpret_cast<const uint8_t*>(&svc_id),
                  reinterpret_cast<const uint8_t*>(&svc_id) + sizeof(svc_id));

    uint16_t inst_id = htons(instance_id);
    result.insert(result.end(),
                  reinterpret_cast<const uint8_t*>(&inst_id),
                  reinterpret_cast<const uint8_t*>(&inst_id) + sizeof(inst_id));

    return result;
}

std::optional<UnregisterServicePayload> UnregisterServicePayload::deserialize(
    const uint8_t* data, size_t length) {
    if (length < 4) {
        return std::nullopt;
    }

    UnregisterServicePayload payload;
    std::memcpy(&payload.service_id, data, 2);
    payload.service_id = ntohs(payload.service_id);

    std::memcpy(&payload.instance_id, data + 2, 2);
    payload.instance_id = ntohs(payload.instance_id);

    return payload;
}

// ============================================================================
// FindServicePayload
// ============================================================================

std::vector<uint8_t> FindServicePayload::serialize() const {
    std::vector<uint8_t> result;

    uint16_t svc_id = htons(service_id);
    result.insert(result.end(),
                  reinterpret_cast<const uint8_t*>(&svc_id),
                  reinterpret_cast<const uint8_t*>(&svc_id) + sizeof(svc_id));

    uint16_t inst_id = htons(instance_id);
    result.insert(result.end(),
                  reinterpret_cast<const uint8_t*>(&inst_id),
                  reinterpret_cast<const uint8_t*>(&inst_id) + sizeof(inst_id));

    return result;
}

std::optional<FindServicePayload> FindServicePayload::deserialize(
    const uint8_t* data, size_t length) {
    if (length < 4) {
        return std::nullopt;
    }

    FindServicePayload payload;
    std::memcpy(&payload.service_id, data, 2);
    payload.service_id = ntohs(payload.service_id);

    std::memcpy(&payload.instance_id, data + 2, 2);
    payload.instance_id = ntohs(payload.instance_id);

    return payload;
}

// ============================================================================
// SubscribePayload
// ============================================================================

std::vector<uint8_t> SubscribePayload::serialize() const {
    std::vector<uint8_t> result;

    uint16_t svc_id = htons(service_id);
    result.insert(result.end(),
                  reinterpret_cast<const uint8_t*>(&svc_id),
                  reinterpret_cast<const uint8_t*>(&svc_id) + sizeof(svc_id));

    uint16_t inst_id = htons(instance_id);
    result.insert(result.end(),
                  reinterpret_cast<const uint8_t*>(&inst_id),
                  reinterpret_cast<const uint8_t*>(&inst_id) + sizeof(inst_id));

    uint16_t eg_id = htons(eventgroup_id);
    result.insert(result.end(),
                  reinterpret_cast<const uint8_t*>(&eg_id),
                  reinterpret_cast<const uint8_t*>(&eg_id) + sizeof(eg_id));

    result.push_back(major_version);

    uint32_t ep_count = htonl(static_cast<uint32_t>(subscriber_endpoints.size()));
    result.insert(result.end(),
                  reinterpret_cast<const uint8_t*>(&ep_count),
                  reinterpret_cast<const uint8_t*>(&ep_count) + sizeof(ep_count));

    for (const auto& ep : subscriber_endpoints) {
        uint8_t addr_len = static_cast<uint8_t>(ep.address.length());
        result.push_back(addr_len);
        result.insert(result.end(), ep.address.begin(), ep.address.end());

        uint16_t port = htons(ep.port);
        result.insert(result.end(),
                      reinterpret_cast<const uint8_t*>(&port),
                      reinterpret_cast<const uint8_t*>(&port) + sizeof(port));

        result.push_back(static_cast<uint8_t>(ep.protocol));
    }

    return result;
}

std::optional<SubscribePayload> SubscribePayload::deserialize(
    const uint8_t* data, size_t length) {
    if (length < 9) {
        return std::nullopt;
    }

    SubscribePayload payload;
    size_t offset = 0;

    std::memcpy(&payload.service_id, data + offset, 2);
    payload.service_id = ntohs(payload.service_id);
    offset += 2;

    std::memcpy(&payload.instance_id, data + offset, 2);
    payload.instance_id = ntohs(payload.instance_id);
    offset += 2;

    std::memcpy(&payload.eventgroup_id, data + offset, 2);
    payload.eventgroup_id = ntohs(payload.eventgroup_id);
    offset += 2;

    payload.major_version = data[offset];
    offset += 1;

    uint32_t ep_count = 0;
    std::memcpy(&ep_count, data + offset, 4);
    ep_count = ntohl(ep_count);
    offset += 4;

    for (uint32_t i = 0; i < ep_count; ++i) {
        if (offset >= length) break;

        uint8_t addr_len = data[offset];
        offset += 1;

        if (offset + addr_len + 3 > length) break;

        msomeip::Endpoint ep;
        ep.address.assign(reinterpret_cast<const char*>(data + offset), addr_len);
        offset += addr_len;

        std::memcpy(&ep.port, data + offset, 2);
        ep.port = ntohs(ep.port);
        offset += 2;

        ep.protocol = static_cast<msomeip::IpProtocol>(data[offset]);
        offset += 1;

        payload.subscriber_endpoints.push_back(ep);
    }

    return payload;
}

// ============================================================================
// UnsubscribePayload
// ============================================================================

std::vector<uint8_t> UnsubscribePayload::serialize() const {
    std::vector<uint8_t> result;

    uint16_t svc_id = htons(service_id);
    result.insert(result.end(),
                  reinterpret_cast<const uint8_t*>(&svc_id),
                  reinterpret_cast<const uint8_t*>(&svc_id) + sizeof(svc_id));

    uint16_t inst_id = htons(instance_id);
    result.insert(result.end(),
                  reinterpret_cast<const uint8_t*>(&inst_id),
                  reinterpret_cast<const uint8_t*>(&inst_id) + sizeof(inst_id));

    uint16_t eg_id = htons(eventgroup_id);
    result.insert(result.end(),
                  reinterpret_cast<const uint8_t*>(&eg_id),
                  reinterpret_cast<const uint8_t*>(&eg_id) + sizeof(eg_id));

    return result;
}

std::optional<UnsubscribePayload> UnsubscribePayload::deserialize(
    const uint8_t* data, size_t length) {
    if (length < 6) {
        return std::nullopt;
    }

    UnsubscribePayload payload;
    size_t offset = 0;

    std::memcpy(&payload.service_id, data + offset, 2);
    payload.service_id = ntohs(payload.service_id);
    offset += 2;

    std::memcpy(&payload.instance_id, data + offset, 2);
    payload.instance_id = ntohs(payload.instance_id);
    offset += 2;

    std::memcpy(&payload.eventgroup_id, data + offset, 2);
    payload.eventgroup_id = ntohs(payload.eventgroup_id);

    return payload;
}

// ============================================================================
// LookupServicePayload
// ============================================================================

std::vector<uint8_t> LookupServicePayload::serialize() const {
    std::vector<uint8_t> result;

    uint16_t svc_id = htons(service_id);
    result.insert(result.end(),
                  reinterpret_cast<const uint8_t*>(&svc_id),
                  reinterpret_cast<const uint8_t*>(&svc_id) + sizeof(svc_id));

    uint16_t inst_id = htons(instance_id);
    result.insert(result.end(),
                  reinterpret_cast<const uint8_t*>(&inst_id),
                  reinterpret_cast<const uint8_t*>(&inst_id) + sizeof(inst_id));

    return result;
}

std::optional<LookupServicePayload> LookupServicePayload::deserialize(
    const uint8_t* data, size_t length) {
    if (length < 4) {
        return std::nullopt;
    }

    LookupServicePayload payload;
    std::memcpy(&payload.service_id, data, 2);
    payload.service_id = ntohs(payload.service_id);

    std::memcpy(&payload.instance_id, data + 2, 2);
    payload.instance_id = ntohs(payload.instance_id);

    return payload;
}

// ============================================================================
// LookupSubscribersPayload
// ============================================================================

std::vector<uint8_t> LookupSubscribersPayload::serialize() const {
    std::vector<uint8_t> result;

    uint16_t svc_id = htons(service_id);
    result.insert(result.end(),
                  reinterpret_cast<const uint8_t*>(&svc_id),
                  reinterpret_cast<const uint8_t*>(&svc_id) + sizeof(svc_id));

    uint16_t inst_id = htons(instance_id);
    result.insert(result.end(),
                  reinterpret_cast<const uint8_t*>(&inst_id),
                  reinterpret_cast<const uint8_t*>(&inst_id) + sizeof(inst_id));

    uint16_t eg_id = htons(eventgroup_id);
    result.insert(result.end(),
                  reinterpret_cast<const uint8_t*>(&eg_id),
                  reinterpret_cast<const uint8_t*>(&eg_id) + sizeof(eg_id));

    return result;
}

std::optional<LookupSubscribersPayload> LookupSubscribersPayload::deserialize(
    const uint8_t* data, size_t length) {
    if (length < 6) {
        return std::nullopt;
    }

    LookupSubscribersPayload payload;
    size_t offset = 0;

    std::memcpy(&payload.service_id, data + offset, 2);
    payload.service_id = ntohs(payload.service_id);
    offset += 2;

    std::memcpy(&payload.instance_id, data + offset, 2);
    payload.instance_id = ntohs(payload.instance_id);
    offset += 2;

    std::memcpy(&payload.eventgroup_id, data + offset, 2);
    payload.eventgroup_id = ntohs(payload.eventgroup_id);

    return payload;
}

// ============================================================================
// HeartbeatPayload
// ============================================================================

std::vector<uint8_t> HeartbeatPayload::serialize() const {
    std::vector<uint8_t> result;

    uint32_t client = htonl(client_id);
    result.insert(result.end(),
                  reinterpret_cast<const uint8_t*>(&client),
                  reinterpret_cast<const uint8_t*>(&client) + sizeof(client));

    uint32_t res = htonl(reserved);
    result.insert(result.end(),
                  reinterpret_cast<const uint8_t*>(&res),
                  reinterpret_cast<const uint8_t*>(&res) + sizeof(res));

    return result;
}

std::optional<HeartbeatPayload> HeartbeatPayload::deserialize(
    const uint8_t* data, size_t length) {
    if (length < 8) {
        return std::nullopt;
    }

    HeartbeatPayload payload;
    std::memcpy(&payload.client_id, data, 4);
    payload.client_id = ntohl(payload.client_id);

    std::memcpy(&payload.reserved, data + 4, 4);
    payload.reserved = ntohl(payload.reserved);

    return payload;
}

// ============================================================================
// ServiceAvailablePayload
// ============================================================================

std::vector<uint8_t> ServiceAvailablePayload::serialize() const {
    std::vector<uint8_t> result;

    uint16_t svc_id = htons(service_id);
    result.insert(result.end(),
                  reinterpret_cast<const uint8_t*>(&svc_id),
                  reinterpret_cast<const uint8_t*>(&svc_id) + sizeof(svc_id));

    uint16_t inst_id = htons(instance_id);
    result.insert(result.end(),
                  reinterpret_cast<const uint8_t*>(&inst_id),
                  reinterpret_cast<const uint8_t*>(&inst_id) + sizeof(inst_id));

    result.push_back(major_version);

    uint32_t minor = htonl(minor_version);
    result.insert(result.end(),
                  reinterpret_cast<const uint8_t*>(&minor),
                  reinterpret_cast<const uint8_t*>(&minor) + sizeof(minor));

    uint32_t ep_count = htonl(static_cast<uint32_t>(endpoints.size()));
    result.insert(result.end(),
                  reinterpret_cast<const uint8_t*>(&ep_count),
                  reinterpret_cast<const uint8_t*>(&ep_count) + sizeof(ep_count));

    for (const auto& ep : endpoints) {
        uint8_t addr_len = static_cast<uint8_t>(ep.address.length());
        result.push_back(addr_len);
        result.insert(result.end(), ep.address.begin(), ep.address.end());

        uint16_t port = htons(ep.port);
        result.insert(result.end(),
                      reinterpret_cast<const uint8_t*>(&port),
                      reinterpret_cast<const uint8_t*>(&port) + sizeof(port));

        result.push_back(static_cast<uint8_t>(ep.protocol));
    }

    return result;
}

std::optional<ServiceAvailablePayload> ServiceAvailablePayload::deserialize(
    const uint8_t* data, size_t length) {
    if (length < 11) {
        return std::nullopt;
    }

    ServiceAvailablePayload payload;
    size_t offset = 0;

    std::memcpy(&payload.service_id, data + offset, 2);
    payload.service_id = ntohs(payload.service_id);
    offset += 2;

    std::memcpy(&payload.instance_id, data + offset, 2);
    payload.instance_id = ntohs(payload.instance_id);
    offset += 2;

    payload.major_version = data[offset];
    offset += 1;

    std::memcpy(&payload.minor_version, data + offset, 4);
    payload.minor_version = ntohl(payload.minor_version);
    offset += 4;

    uint32_t ep_count = 0;
    std::memcpy(&ep_count, data + offset, 4);
    ep_count = ntohl(ep_count);
    offset += 4;

    for (uint32_t i = 0; i < ep_count; ++i) {
        if (offset >= length) break;

        uint8_t addr_len = data[offset];
        offset += 1;

        if (offset + addr_len + 3 > length) break;

        msomeip::Endpoint ep;
        ep.address.assign(reinterpret_cast<const char*>(data + offset), addr_len);
        offset += addr_len;

        std::memcpy(&ep.port, data + offset, 2);
        ep.port = ntohs(ep.port);
        offset += 2;

        ep.protocol = static_cast<msomeip::IpProtocol>(data[offset]);
        offset += 1;

        payload.endpoints.push_back(ep);
    }

    return payload;
}

// ============================================================================
// SubscriptionAckPayload
// ============================================================================

std::vector<uint8_t> SubscriptionAckPayload::serialize() const {
    std::vector<uint8_t> result;

    uint16_t svc_id = htons(service_id);
    result.insert(result.end(),
                  reinterpret_cast<const uint8_t*>(&svc_id),
                  reinterpret_cast<const uint8_t*>(&svc_id) + sizeof(svc_id));

    uint16_t inst_id = htons(instance_id);
    result.insert(result.end(),
                  reinterpret_cast<const uint8_t*>(&inst_id),
                  reinterpret_cast<const uint8_t*>(&inst_id) + sizeof(inst_id));

    uint16_t eg_id = htons(eventgroup_id);
    result.insert(result.end(),
                  reinterpret_cast<const uint8_t*>(&eg_id),
                  reinterpret_cast<const uint8_t*>(&eg_id) + sizeof(eg_id));

    result.push_back(acknowledged ? 0x01 : 0x00);

    return result;
}

std::optional<SubscriptionAckPayload> SubscriptionAckPayload::deserialize(
    const uint8_t* data, size_t length) {
    if (length < 7) {
        return std::nullopt;
    }

    SubscriptionAckPayload payload;
    size_t offset = 0;

    std::memcpy(&payload.service_id, data + offset, 2);
    payload.service_id = ntohs(payload.service_id);
    offset += 2;

    std::memcpy(&payload.instance_id, data + offset, 2);
    payload.instance_id = ntohs(payload.instance_id);
    offset += 2;

    std::memcpy(&payload.eventgroup_id, data + offset, 2);
    payload.eventgroup_id = ntohs(payload.eventgroup_id);
    offset += 2;

    payload.acknowledged = (data[offset] != 0x00);

    return payload;
}

// ============================================================================
// LookupResultPayload
// ============================================================================

std::vector<uint8_t> LookupResultPayload::serialize() const {
    std::vector<uint8_t> result;

    uint32_t count = htonl(static_cast<uint32_t>(services.size()));
    result.insert(result.end(),
                  reinterpret_cast<const uint8_t*>(&count),
                  reinterpret_cast<const uint8_t*>(&count) + sizeof(count));

    for (const auto& svc : services) {
        uint16_t svc_id = htons(svc.service_id);
        result.insert(result.end(),
                      reinterpret_cast<const uint8_t*>(&svc_id),
                      reinterpret_cast<const uint8_t*>(&svc_id) + sizeof(svc_id));

        uint16_t inst_id = htons(svc.instance_id);
        result.insert(result.end(),
                      reinterpret_cast<const uint8_t*>(&inst_id),
                      reinterpret_cast<const uint8_t*>(&inst_id) + sizeof(inst_id));

        result.push_back(svc.major_version);

        uint32_t minor = htonl(svc.minor_version);
        result.insert(result.end(),
                      reinterpret_cast<const uint8_t*>(&minor),
                      reinterpret_cast<const uint8_t*>(&minor) + sizeof(minor));

        uint32_t ttl_val = htonl(svc.ttl);
        result.insert(result.end(),
                      reinterpret_cast<const uint8_t*>(&ttl_val),
                      reinterpret_cast<const uint8_t*>(&ttl_val) + sizeof(ttl_val));

        result.push_back(svc.is_local ? 0x01 : 0x00);

        uint32_t ep_count = htonl(static_cast<uint32_t>(svc.endpoints.size()));
        result.insert(result.end(),
                      reinterpret_cast<const uint8_t*>(&ep_count),
                      reinterpret_cast<const uint8_t*>(&ep_count) + sizeof(ep_count));

        for (const auto& ep : svc.endpoints) {
            uint8_t addr_len = static_cast<uint8_t>(ep.address.length());
            result.push_back(addr_len);
            result.insert(result.end(), ep.address.begin(), ep.address.end());

            uint16_t port = htons(ep.port);
            result.insert(result.end(),
                          reinterpret_cast<const uint8_t*>(&port),
                          reinterpret_cast<const uint8_t*>(&port) + sizeof(port));

            result.push_back(static_cast<uint8_t>(ep.protocol));
        }
    }

    return result;
}

std::optional<LookupResultPayload> LookupResultPayload::deserialize(
    const uint8_t* data, size_t length) {
    if (length < 4) {
        return std::nullopt;
    }

    LookupResultPayload payload;
    size_t offset = 0;

    uint32_t count = 0;
    std::memcpy(&count, data + offset, 4);
    count = ntohl(count);
    offset += 4;

    for (uint32_t i = 0; i < count; ++i) {
        if (offset + 14 > length) break;

        ServiceRegistryEntry entry;
        std::memcpy(&entry.service_id, data + offset, 2);
        entry.service_id = ntohs(entry.service_id);
        offset += 2;

        std::memcpy(&entry.instance_id, data + offset, 2);
        entry.instance_id = ntohs(entry.instance_id);
        offset += 2;

        entry.major_version = data[offset];
        offset += 1;

        std::memcpy(&entry.minor_version, data + offset, 4);
        entry.minor_version = ntohl(entry.minor_version);
        offset += 4;

        std::memcpy(&entry.ttl, data + offset, 4);
        entry.ttl = ntohl(entry.ttl);
        offset += 4;

        entry.is_local = (data[offset] != 0x00);
        offset += 1;

        uint32_t ep_count = 0;
        std::memcpy(&ep_count, data + offset, 4);
        ep_count = ntohl(ep_count);
        offset += 4;

        for (uint32_t j = 0; j < ep_count; ++j) {
            if (offset >= length) break;

            uint8_t addr_len = data[offset];
            offset += 1;

            if (offset + addr_len + 3 > length) break;

            msomeip::Endpoint ep;
            ep.address.assign(reinterpret_cast<const char*>(data + offset), addr_len);
            offset += addr_len;

            std::memcpy(&ep.port, data + offset, 2);
            ep.port = ntohs(ep.port);
            offset += 2;

            ep.protocol = static_cast<msomeip::IpProtocol>(data[offset]);
            offset += 1;

            entry.endpoints.push_back(ep);
        }

        payload.services.push_back(entry);
    }

    return payload;
}

// ============================================================================
// ErrorPayload
// ============================================================================

std::vector<uint8_t> ErrorPayload::serialize() const {
    std::vector<uint8_t> result;
    result.push_back(error_code);
    result.insert(result.end(), reserved, reserved + 3);
    return result;
}

std::optional<ErrorPayload> ErrorPayload::deserialize(
    const uint8_t* data, size_t length) {
    if (length < 4) {
        return std::nullopt;
    }

    ErrorPayload payload;
    payload.error_code = data[0];
    std::memcpy(payload.reserved, data + 1, 3);

    return payload;
}

}  // namespace mrouting
}  // namespace moss
