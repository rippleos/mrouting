#include "mrouting/network_transport.h"

#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <cstring>
#include <iostream>

namespace moss {
namespace mrouting {

NetworkTransport::NetworkTransport() = default;

NetworkTransport::~NetworkTransport() {
    stop();
    if (socket_fd_ >= 0) {
        close(socket_fd_);
    }
}

bool NetworkTransport::init(const std::string& multicast_address, uint16_t multicast_port) {
    multicast_address_ = multicast_address;
    multicast_port_ = multicast_port;

    // Create UDP socket
    socket_fd_ = socket(AF_INET, SOCK_DGRAM, 0);
    if (socket_fd_ < 0) {
        std::cerr << "[NetworkTransport] Failed to create socket" << std::endl;
        return false;
    }

    // Allow address reuse
    int reuse = 1;
    if (setsockopt(socket_fd_, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse)) < 0) {
        std::cerr << "[NetworkTransport] Failed to set SO_REUSEADDR" << std::endl;
        close(socket_fd_);
        socket_fd_ = -1;
        return false;
    }

    // Bind to multicast port
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(multicast_port);
    addr.sin_addr.s_addr = INADDR_ANY;

    if (bind(socket_fd_, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0) {
        std::cerr << "[NetworkTransport] Failed to bind to port " << multicast_port << std::endl;
        close(socket_fd_);
        socket_fd_ = -1;
        return false;
    }

    // Join multicast group
    ip_mreq mreq{};
    mreq.imr_multiaddr.s_addr = inet_addr(multicast_address.c_str());
    mreq.imr_interface.s_addr = INADDR_ANY;

    if (setsockopt(socket_fd_, IPPROTO_IP, IP_ADD_MEMBERSHIP, &mreq, sizeof(mreq)) < 0) {
        std::cerr << "[NetworkTransport] Failed to join multicast group " << multicast_address << std::endl;
        // Continue anyway - might still work for sending
    }

    // Get actual bound port
    socklen_t addr_len = sizeof(addr);
    if (getsockname(socket_fd_, reinterpret_cast<sockaddr*>(&addr), &addr_len) == 0) {
        local_port_ = ntohs(addr.sin_port);
    }

    std::cout << "[NetworkTransport] Initialized on port " << local_port_
              << ", multicast " << multicast_address_ << std::endl;

    return true;
}

void NetworkTransport::start() {
    if (running_.exchange(true)) {
        return;
    }

    receive_thread_ = std::thread(&NetworkTransport::receive_thread, this);
}

void NetworkTransport::stop() {
    if (!running_.exchange(false)) {
        return;
    }

    if (socket_fd_ >= 0) {
        shutdown(socket_fd_, SHUT_RDWR);
    }

    if (receive_thread_.joinable()) {
        receive_thread_.join();
    }
}

bool NetworkTransport::send_multicast(const std::vector<uint8_t>& data) {
    if (socket_fd_ < 0) {
        return false;
    }

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(multicast_port_);
    addr.sin_addr.s_addr = inet_addr(multicast_address_.c_str());

    ssize_t sent = sendto(socket_fd_, data.data(), data.size(), MSG_NOSIGNAL,
                           reinterpret_cast<sockaddr*>(&addr), sizeof(addr));

    return sent == static_cast<ssize_t>(data.size());
}

bool NetworkTransport::send_unicast(const std::string& address, uint16_t port,
                                     const std::vector<uint8_t>& data) {
    if (socket_fd_ < 0) {
        return false;
    }

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    addr.sin_addr.s_addr = inet_addr(address.c_str());

    ssize_t sent = sendto(socket_fd_, data.data(), data.size(), MSG_NOSIGNAL,
                           reinterpret_cast<sockaddr*>(&addr), sizeof(addr));

    return sent == static_cast<ssize_t>(data.size());
}

void NetworkTransport::set_message_callback(MessageCallback callback) {
    std::lock_guard<std::mutex> lock(callback_mutex_);
    message_callback_ = std::move(callback);
}

void NetworkTransport::receive_thread() {
    std::vector<uint8_t> buffer(65536);

    while (running_) {
        sockaddr_in src_addr{};
        socklen_t addr_len = sizeof(src_addr);

        ssize_t received = recvfrom(socket_fd_, buffer.data(), buffer.size(), 0,
                                     reinterpret_cast<sockaddr*>(&src_addr), &addr_len);

        if (received <= 0) {
            if (running_) {
                // Error or shutdown
            }
            continue;
        }

        // Create network message
        NetworkMessage msg;
        msg.data.assign(buffer.begin(), buffer.begin() + received);
        msg.source_address = inet_ntoa(src_addr.sin_addr);
        msg.source_port = ntohs(src_addr.sin_port);

        // Call callback
        MessageCallback cb;
        {
            std::lock_guard<std::mutex> lock(callback_mutex_);
            cb = message_callback_;
        }

        if (cb) {
            cb(msg);
        }
    }
}

} // namespace mrouting
} // namespace moss
