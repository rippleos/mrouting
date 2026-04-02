#pragma once

#include "types.h"
#include "message.h"
#include "route_table.h"
#include "endpoint_manager.h"
#include <memory>
#include <functional>
#include <atomic>
#include <queue>
#include <mutex>
#include <condition_variable>
#include <thread>

namespace moss {
namespace mrouting {

class RouteManager;

class SdHandler {
public:
    SdHandler();
    ~SdHandler();

    // Initialize with route manager reference
    void init(RouteManager* route_manager);

    // Process incoming command
    void process_command(const RouteCommand& cmd);

    // Handle REGISTER_SERVICE
    void handle_register_service(const RouteCommand& cmd);

    // Handle UNREGISTER_SERVICE
    void handle_unregister_service(const RouteCommand& cmd);

    // Handle FIND_SERVICE
    void handle_find_service(const RouteCommand& cmd);

    // Handle SUBSCRIBE
    void handle_subscribe(const RouteCommand& cmd);

    // Handle UNSUBSCRIBE
    void handle_unsubscribe(const RouteCommand& cmd);

    // Handle LOOKUP_SERVICE
    void handle_lookup_service(const RouteCommand& cmd);

    // Handle LOOKUP_SUBSCRIBERS
    void handle_lookup_subscribers(const RouteCommand& cmd);

    // Handle HEARTBEAT
    void handle_heartbeat(const RouteCommand& cmd);

    // Send response
    void send_response(uint32_t sequence, RouteResponseType type,
                       const std::vector<uint8_t>& payload);

    // Send error response
    void send_error(uint32_t sequence, uint8_t error_code);

    // Set callbacks
    void set_send_response_callback(std::function<void(const RouteResponse&)> callback);

private:
    RouteManager* route_manager_;
    std::function<void(const RouteResponse&)> send_response_callback_;
};

}  // namespace mrouting
}  // namespace moss
