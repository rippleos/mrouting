#include "mrouting/sd_handler.h"
#include "mrouting/route_manager.h"
#include <arpa/inet.h>

namespace moss {
namespace mrouting {

SdHandler::SdHandler()
    : route_manager_(nullptr) {
}

SdHandler::~SdHandler() {
}

void SdHandler::init(RouteManager* route_manager) {
    route_manager_ = route_manager;
}

void SdHandler::process_command(const RouteCommand& cmd) {
    switch (cmd.header.type) {
        case RouteCommandType::REGISTER_SERVICE:
            handle_register_service(cmd);
            break;
        case RouteCommandType::UNREGISTER_SERVICE:
            handle_unregister_service(cmd);
            break;
        case RouteCommandType::FIND_SERVICE:
            handle_find_service(cmd);
            break;
        case RouteCommandType::SUBSCRIBE:
            handle_subscribe(cmd);
            break;
        case RouteCommandType::UNSUBSCRIBE:
            handle_unsubscribe(cmd);
            break;
        case RouteCommandType::LOOKUP_SERVICE:
            handle_lookup_service(cmd);
            break;
        case RouteCommandType::LOOKUP_SUBSCRIBERS:
            handle_lookup_subscribers(cmd);
            break;
        case RouteCommandType::HEARTBEAT:
            handle_heartbeat(cmd);
            break;
        default:
            send_error(cmd.header.sequence, 0xFF); // Unknown command
            break;
    }
}

void SdHandler::handle_register_service(const RouteCommand& cmd) {
    auto payload = RegisterServicePayload::deserialize(cmd.payload.data(), cmd.payload.size());
    if (!payload) {
        send_error(cmd.header.sequence, 0x04); // Malformed message
        return;
    }

    ServiceRegistryEntry entry;
    entry.service_id = payload->service_id;
    entry.instance_id = payload->instance_id;
    entry.major_version = payload->major_version;
    entry.minor_version = payload->minor_version;
    entry.ttl = payload->ttl;
    entry.endpoints = payload->endpoints;
    entry.is_local = true; // Client registering is local to MRouting

    // Register in route table
    if (route_manager_) {
        route_manager_->register_service(entry, cmd.header.client_id);
    }

    // Send ACK response
    LookupResultPayload result_payload;
    result_payload.services.push_back(entry);
    auto response_payload = result_payload.serialize();
    send_response(cmd.header.sequence, RouteResponseType::LOOKUP_RESULT, response_payload);
}

void SdHandler::handle_unregister_service(const RouteCommand& cmd) {
    auto payload = UnregisterServicePayload::deserialize(cmd.payload.data(), cmd.payload.size());
    if (!payload) {
        send_error(cmd.header.sequence, 0x04);
        return;
    }

    if (route_manager_) {
        route_manager_->unregister_service(payload->service_id, payload->instance_id);
    }

    // Send ACK - no payload needed
    send_response(cmd.header.sequence, RouteResponseType::SERVICE_UNAVAILABLE, {});
}

void SdHandler::handle_find_service(const RouteCommand& cmd) {
    auto payload = FindServicePayload::deserialize(cmd.payload.data(), cmd.payload.size());
    if (!payload) {
        send_error(cmd.header.sequence, 0x04);
        return;
    }

    if (route_manager_) {
        auto services = route_manager_->find_services(payload->service_id);

        LookupResultPayload result_payload;
        result_payload.services = services;
        auto response_payload = result_payload.serialize();
        send_response(cmd.header.sequence, RouteResponseType::LOOKUP_RESULT, response_payload);

        // Also send SERVICE_AVAILABLE for each found service
        for (const auto& service : services) {
            ServiceAvailablePayload avail_payload;
            avail_payload.service_id = service.service_id;
            avail_payload.instance_id = service.instance_id;
            avail_payload.major_version = service.major_version;
            avail_payload.minor_version = service.minor_version;
            avail_payload.endpoints = service.endpoints;

            auto avail_response = avail_payload.serialize();
            send_response(cmd.header.sequence, RouteResponseType::SERVICE_AVAILABLE, avail_response);
        }
    } else {
        send_error(cmd.header.sequence, 0x04);
    }
}

void SdHandler::handle_subscribe(const RouteCommand& cmd) {
    auto payload = SubscribePayload::deserialize(cmd.payload.data(), cmd.payload.size());
    if (!payload) {
        send_error(cmd.header.sequence, 0x04);
        return;
    }

    SubscriptionEntry entry;
    entry.service_id = payload->service_id;
    entry.instance_id = payload->instance_id;
    entry.eventgroup_id = payload->eventgroup_id;
    entry.major_version = payload->major_version;
    entry.subscribers = payload->subscriber_endpoints;
    entry.ttl = 30000; // Default TTL

    if (route_manager_) {
        // Check if service exists
        auto service = route_manager_->find_service(payload->service_id, payload->instance_id);
        if (service) {
            route_manager_->subscribe(entry);
            send_response(cmd.header.sequence, RouteResponseType::SUBSCRIPTION_ACK, {});
        } else {
            // Service not found - send NACK
            SubscriptionAckPayload nack_payload;
            nack_payload.service_id = payload->service_id;
            nack_payload.instance_id = payload->instance_id;
            nack_payload.eventgroup_id = payload->eventgroup_id;
            nack_payload.acknowledged = false;

            auto nack_response = nack_payload.serialize();
            send_response(cmd.header.sequence, RouteResponseType::SUBSCRIPTION_NACK, nack_response);
        }
    } else {
        send_error(cmd.header.sequence, 0x04);
    }
}

void SdHandler::handle_unsubscribe(const RouteCommand& cmd) {
    auto payload = UnsubscribePayload::deserialize(cmd.payload.data(), cmd.payload.size());
    if (!payload) {
        send_error(cmd.header.sequence, 0x04);
        return;
    }

    if (route_manager_) {
        route_manager_->unsubscribe(payload->service_id, payload->instance_id,
                                    payload->eventgroup_id);
    }

    // Send ACK
    send_response(cmd.header.sequence, RouteResponseType::SUBSCRIPTION_NACK, {});
}

void SdHandler::handle_lookup_service(const RouteCommand& cmd) {
    auto payload = LookupServicePayload::deserialize(cmd.payload.data(), cmd.payload.size());
    if (!payload) {
        send_error(cmd.header.sequence, 0x04);
        return;
    }

    if (route_manager_) {
        auto service = route_manager_->find_service(payload->service_id, payload->instance_id);

        LookupResultPayload result_payload;
        if (service) {
            result_payload.services.push_back(*service);
        }
        auto response_payload = result_payload.serialize();
        send_response(cmd.header.sequence, RouteResponseType::LOOKUP_RESULT, response_payload);
    } else {
        send_error(cmd.header.sequence, 0x04);
    }
}

void SdHandler::handle_lookup_subscribers(const RouteCommand& cmd) {
    auto payload = LookupSubscribersPayload::deserialize(cmd.payload.data(), cmd.payload.size());
    if (!payload) {
        send_error(cmd.header.sequence, 0x04);
        return;
    }

    if (route_manager_) {
        auto subscribers = route_manager_->get_subscribers(payload->service_id,
                                                            payload->instance_id,
                                                            payload->eventgroup_id);

        // Build response with subscriber endpoints
        std::vector<uint8_t> response_payload;
        uint32_t count = htonl(static_cast<uint32_t>(subscribers.size()));
        response_payload.insert(response_payload.end(),
                               reinterpret_cast<const uint8_t*>(&count),
                               reinterpret_cast<const uint8_t*>(&count) + sizeof(count));

        for (const auto& ep : subscribers) {
            uint8_t addr_len = static_cast<uint8_t>(ep.address.length());
            response_payload.push_back(addr_len);
            response_payload.insert(response_payload.end(), ep.address.begin(), ep.address.end());

            uint16_t port = htons(ep.port);
            response_payload.insert(response_payload.end(),
                                   reinterpret_cast<const uint8_t*>(&port),
                                   reinterpret_cast<const uint8_t*>(&port) + sizeof(port));

            response_payload.push_back(static_cast<uint8_t>(ep.protocol));
        }

        send_response(cmd.header.sequence, RouteResponseType::LOOKUP_RESULT, response_payload);
    } else {
        send_error(cmd.header.sequence, 0x04);
    }
}

void SdHandler::handle_heartbeat(const RouteCommand& cmd) {
    auto payload = HeartbeatPayload::deserialize(cmd.payload.data(), cmd.payload.size());
    if (!payload) {
        send_error(cmd.header.sequence, 0x04);
        return;
    }

    if (route_manager_) {
        route_manager_->update_heartbeat(payload->client_id);
    }

    // Heartbeat ACK - no payload
    send_response(cmd.header.sequence, RouteResponseType::ERROR, {});
}

void SdHandler::send_response(uint32_t sequence, RouteResponseType type,
                              const std::vector<uint8_t>& payload) {
    RouteResponse rsp;
    rsp.header.sequence = sequence;
    rsp.header.type = type;
    rsp.header.payload_length = static_cast<uint32_t>(payload.size());
    rsp.payload = payload;

    if (send_response_callback_) {
        send_response_callback_(rsp);
    }
}

void SdHandler::send_error(uint32_t sequence, uint8_t error_code) {
    ErrorPayload error_payload;
    error_payload.error_code = error_code;
    error_payload.reserved[0] = 0;
    error_payload.reserved[1] = 0;
    error_payload.reserved[2] = 0;

    auto payload = error_payload.serialize();
    send_response(sequence, RouteResponseType::ERROR, payload);
}

void SdHandler::set_send_response_callback(
    std::function<void(const RouteResponse&)> callback) {
    send_response_callback_ = callback;
}

}  // namespace mrouting
}  // namespace moss
