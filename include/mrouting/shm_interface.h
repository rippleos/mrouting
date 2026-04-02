#pragma once

#include "types.h"
#include "message.h"
#include <shm/shm_api.h>
#include <string>
#include <memory>
#include <functional>
#include <atomic>
#include <queue>
#include <mutex>
#include <condition_variable>

namespace moss {
namespace mrouting {

class ShmInterface {
public:
    ShmInterface() = default;
    ~ShmInterface();

    // Disable copy
    ShmInterface(const ShmInterface&) = delete;
    ShmInterface& operator=(const ShmInterface&) = delete;

    // Create shared memory server (MRouting side)
    bool create_server(const std::string& name, size_t data_size = DEFAULT_SHM_SIZE);

    // Join shared memory as client (MSomeip side)
    bool join_client(const std::string& name);

    // Close connection
    void close();

    // Check if this is a server
    bool is_server() const { return is_server_; }

    // Get shared memory data pointer
    void* get_data_ptr() const;

    // Get shared memory data size
    size_t get_data_size() const;

    // Get notify file descriptor
    int get_notify_fd() const;

    // Push command to queue (for client)
    bool push_command(const RouteCommand& cmd);

    // Pop command from queue (for server)
    std::optional<RouteCommand> pop_command();

    // Push response to queue (for server)
    bool push_response(const RouteResponse& rsp);

    // Pop response from queue (for client)
    std::optional<RouteResponse> pop_response();

    // Update service registry in shared memory
    void update_service_registry(const std::vector<ServiceRegistryEntry>& entries);

    // Get service registry from shared memory
    std::vector<ServiceRegistryEntry> get_service_registry() const;

    // Notify other side
    void notify();

    // Wait for notification
    bool wait(int timeout_ms);

    // Consume notification
    void consume_notify();

    // Get/Set sequence number
    uint32_t get_next_sequence() { return sequence_.fetch_add(1); }

    // Get client count
    uint32_t get_client_count() const;

private:
    // Initialize shared memory layout
    void init_layout();

    // Get command queue pointer
    ShmCommandQueue* get_command_queue() const;

    // Get response queue pointer
    ShmResponseQueue* get_response_queue() const;

    // Get service registry pointer
    ShmServiceRegistry* get_service_registry_ptr() const;

    // Lock/unlock shared memory
    bool lock(int timeout_ms);
    void unlock();

    // Shared memory handle
    struct shm_handle_impl* shm_handle_ = nullptr;

    // Shared memory data pointer
    void* shm_data_ = nullptr;

    // Shared memory data size
    size_t shm_data_size_ = 0;

    // Is server
    bool is_server_ = false;

    // Sequence counter
    std::atomic<uint32_t> sequence_{1};

    // Local command queue for server
    std::queue<RouteCommand> local_command_queue_;
    std::mutex local_command_mutex_;

    // Local response queue for client
    std::queue<RouteResponse> local_response_queue_;
    std::mutex local_response_mutex_;

    // Notify file descriptor
    int notify_fd_ = -1;
};

}  // namespace mrouting
}  // namespace moss
