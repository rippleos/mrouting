#pragma once

#include "mrouting/types.h"
#include <string>
#include <vector>
#include <functional>
#include <thread>
#include <atomic>
#include <mutex>

namespace moss {
namespace mrouting {

// Network transport for remote service discovery
// Supports UDP multicast for service announcements

struct NetworkMessage {
    std::vector<uint8_t> data;
    std::string source_address;
    uint16_t source_port;
};

class NetworkTransport {
public:
    using MessageCallback = std::function<void(const NetworkMessage& msg)>;

    NetworkTransport();
    ~NetworkTransport();

    // Non-copyable
    NetworkTransport(const NetworkTransport&) = delete;
    NetworkTransport& operator=(const NetworkTransport&) = delete;

    // Initialize transport
    // multicast_address: multicast group to join (e.g., "239.0.0.1")
    // multicast_port: port for multicast communication
    bool init(const std::string& multicast_address, uint16_t multicast_port);

    // Start/stop
    void start();
    void stop();

    // Send message to multicast group
    bool send_multicast(const std::vector<uint8_t>& data);

    // Send message to specific endpoint
    bool send_unicast(const std::string& address, uint16_t port,
                      const std::vector<uint8_t>& data);

    // Set message received callback
    void set_message_callback(MessageCallback callback);

    // Check if running
    bool is_running() const { return running_.load(); }

    // Get local port
    uint16_t get_local_port() const { return local_port_; }

private:
    void receive_thread();

    int socket_fd_ = -1;
    std::string multicast_address_;
    uint16_t multicast_port_ = 0;
    uint16_t local_port_ = 0;

    std::atomic<bool> running_{false};
    std::thread receive_thread_;

    MessageCallback message_callback_;
    mutable std::mutex callback_mutex_;
};

} // namespace mrouting
} // namespace moss
