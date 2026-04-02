#include "mrouting/shm_interface.h"
#include <shm/shm_api.h>
#include <cstring>
#include <algorithm>
#include <arpa/inet.h>

namespace moss {
namespace mrouting {

ShmInterface::~ShmInterface() {
    close();
}

bool ShmInterface::create_server(const std::string& name, size_t data_size) {
    struct shm_handle_impl* handle = nullptr;
    shm_error_t err = shm_server_create(name.c_str(), data_size,
                                        static_cast<shm_permission_t>(SHM_PERM_READ | SHM_PERM_WRITE),
                                        SHM_FLAG_NONE, &handle);
    if (err != SHM_OK || handle == nullptr) {
        return false;
    }

    shm_handle_ = handle;
    shm_data_ = shm_get_data_ptr(handle);
    shm_data_size_ = shm_get_data_size(handle);
    is_server_ = true;
    notify_fd_ = shm_get_notify_fd(handle);

    if (shm_data_ != nullptr) {
        std::memset(shm_data_, 0, shm_data_size_);
        init_layout();
    }

    return true;
}

bool ShmInterface::join_client(const std::string& name) {
    struct shm_handle_impl* handle = nullptr;
    shm_error_t err = shm_client_connect(name.c_str(),
                                        static_cast<shm_permission_t>(SHM_PERM_READ | SHM_PERM_WRITE),
                                        &handle);
    if (err != SHM_OK || handle == nullptr) {
        return false;
    }

    shm_handle_ = handle;
    shm_data_ = shm_get_data_ptr(handle);
    shm_data_size_ = shm_get_data_size(handle);
    is_server_ = false;
    notify_fd_ = shm_get_notify_fd(handle);

    return true;
}

void ShmInterface::close() {
    if (shm_handle_ != nullptr) {
        shm_close(&shm_handle_);
        shm_handle_ = nullptr;
        shm_data_ = nullptr;
        shm_data_size_ = 0;
        notify_fd_ = -1;
    }
}

void* ShmInterface::get_data_ptr() const {
    return shm_data_;
}

size_t ShmInterface::get_data_size() const {
    return shm_data_size_;
}

int ShmInterface::get_notify_fd() const {
    return notify_fd_;
}

void ShmInterface::init_layout() {
    if (shm_data_ == nullptr) return;

    auto* header = static_cast<ShmHeader*>(shm_data_);

    // Set magic and version
    header->magic = ROUTING_MAGIC;
    header->version = ROUTING_VERSION;
    header->flags = 0;
    header->client_count = 0;

    // Layout:
    // [ShmHeader]
    // [Command Queue]
    // [Response Queue]
    // [Service Registry]

    constexpr size_t HEADER_SIZE = sizeof(ShmHeader);
    constexpr size_t CMD_QUEUE_SIZE = 8192;
    constexpr size_t RSP_QUEUE_SIZE = 8192;
    size_t SR_SIZE = shm_data_size_ - HEADER_SIZE - CMD_QUEUE_SIZE - RSP_QUEUE_SIZE;

    header->command_queue_offset = HEADER_SIZE;
    header->command_queue_size = CMD_QUEUE_SIZE;
    header->response_queue_offset = HEADER_SIZE + CMD_QUEUE_SIZE;
    header->response_queue_size = RSP_QUEUE_SIZE;
    header->service_registry_offset = HEADER_SIZE + CMD_QUEUE_SIZE + RSP_QUEUE_SIZE;
    header->service_registry_size = SR_SIZE;

    // Initialize queues
    auto* cmd_queue = get_command_queue();
    if (cmd_queue) {
        cmd_queue->count = 0;
        cmd_queue->read_index = 0;
        cmd_queue->write_index = 0;
        cmd_queue->capacity = (CMD_QUEUE_SIZE - sizeof(ShmCommandQueue)) /
                               (sizeof(uint32_t) + sizeof(RouteCommandHeader) + 256);
    }

    auto* rsp_queue = get_response_queue();
    if (rsp_queue) {
        rsp_queue->count = 0;
        rsp_queue->read_index = 0;
        rsp_queue->write_index = 0;
        rsp_queue->capacity = (RSP_QUEUE_SIZE - sizeof(ShmResponseQueue)) /
                               (sizeof(uint32_t) + sizeof(RouteResponseHeader) + 256);
    }

    auto* sr = get_service_registry_ptr();
    if (sr) {
        sr->count = 0;
    }
}

ShmCommandQueue* ShmInterface::get_command_queue() const {
    if (shm_data_ == nullptr) return nullptr;
    auto* header = static_cast<ShmHeader*>(shm_data_);
    return reinterpret_cast<ShmCommandQueue*>(
        static_cast<uint8_t*>(shm_data_) + header->command_queue_offset);
}

ShmResponseQueue* ShmInterface::get_response_queue() const {
    if (shm_data_ == nullptr) return nullptr;
    auto* header = static_cast<ShmHeader*>(shm_data_);
    return reinterpret_cast<ShmResponseQueue*>(
        static_cast<uint8_t*>(shm_data_) + header->response_queue_offset);
}

ShmServiceRegistry* ShmInterface::get_service_registry_ptr() const {
    if (shm_data_ == nullptr) return nullptr;
    auto* header = static_cast<ShmHeader*>(shm_data_);
    return reinterpret_cast<ShmServiceRegistry*>(
        static_cast<uint8_t*>(shm_data_) + header->service_registry_offset);
}

bool ShmInterface::push_command(const RouteCommand& cmd) {
    if (is_server_) {
        // Server: push to local queue
        std::lock_guard<std::mutex> lock(local_command_mutex_);
        local_command_queue_.push(cmd);
        return true;
    }

    // Client: push to shared memory
    if (shm_data_ == nullptr) return false;

    lock(1000);
    auto* queue = get_command_queue();
    if (!queue) {
        unlock();
        return false;
    }

    if (queue->count >= queue->capacity) {
        unlock();
        return false;
    }

    // Serialize command
    auto serialized = cmd.serialize();
    uint32_t cmd_size = static_cast<uint32_t>(serialized.size());

    // Get write position
    uint8_t* queue_data = static_cast<uint8_t*>(shm_data_) +
        reinterpret_cast<ShmHeader*>(shm_data_)->command_queue_offset + sizeof(ShmCommandQueue);

    size_t offset = queue->write_index * (sizeof(uint32_t) + sizeof(RouteCommandHeader) + 256);

    // Write size
    std::memcpy(queue_data + offset, &cmd_size, sizeof(uint32_t));
    offset += sizeof(uint32_t);

    // Write header + payload
    if (serialized.size() > 0) {
        std::memcpy(queue_data + offset, serialized.data(), std::min(serialized.size(), size_t(256)));
    }

    queue->write_index = (queue->write_index + 1) % queue->capacity;
    queue->count++;

    unlock();
    notify();

    return true;
}

std::optional<RouteCommand> ShmInterface::pop_command() {
    if (is_server_) {
        // Server: pop from local queue
        std::lock_guard<std::mutex> lock(local_command_mutex_);
        if (local_command_queue_.empty()) {
            return std::nullopt;
        }
        auto cmd = local_command_queue_.front();
        local_command_queue_.pop();
        return cmd;
    }

    // Client: pop from shared memory (not typically used by client)
    return std::nullopt;
}

bool ShmInterface::push_response(const RouteResponse& rsp) {
    if (!is_server_) {
        // Client: push to local queue
        std::lock_guard<std::mutex> lock(local_response_mutex_);
        local_response_queue_.push(rsp);
        return true;
    }

    // Server: push to shared memory
    if (shm_data_ == nullptr) return false;

    lock(1000);
    auto* queue = get_response_queue();
    if (!queue) {
        unlock();
        return false;
    }

    if (queue->count >= queue->capacity) {
        unlock();
        return false;
    }

    // Serialize response
    auto serialized = rsp.serialize();
    uint32_t rsp_size = static_cast<uint32_t>(serialized.size());

    // Get write position
    uint8_t* queue_data = static_cast<uint8_t*>(shm_data_) +
        reinterpret_cast<ShmHeader*>(shm_data_)->response_queue_offset + sizeof(ShmResponseQueue);

    size_t offset = queue->write_index * (sizeof(uint32_t) + sizeof(RouteResponseHeader) + 256);

    // Write size
    std::memcpy(queue_data + offset, &rsp_size, sizeof(uint32_t));
    offset += sizeof(uint32_t);

    // Write header + payload
    if (serialized.size() > 0) {
        std::memcpy(queue_data + offset, serialized.data(), std::min(serialized.size(), size_t(256)));
    }

    queue->write_index = (queue->write_index + 1) % queue->capacity;
    queue->count++;

    unlock();
    notify();

    return true;
}

std::optional<RouteResponse> ShmInterface::pop_response() {
    if (!is_server_) {
        // Client: pop from local queue
        std::lock_guard<std::mutex> lock(local_response_mutex_);
        if (local_response_queue_.empty()) {
            return std::nullopt;
        }
        auto rsp = local_response_queue_.front();
        local_response_queue_.pop();
        return rsp;
    }

    // Server: pop from shared memory (not typically used by server)
    return std::nullopt;
}

void ShmInterface::update_service_registry(const std::vector<ServiceRegistryEntry>& entries) {
    if (shm_data_ == nullptr) return;

    lock(1000);
    auto* sr = get_service_registry_ptr();
    if (!sr) {
        unlock();
        return;
    }

    uint8_t* sr_data = static_cast<uint8_t*>(shm_data_) +
        reinterpret_cast<ShmHeader*>(shm_data_)->service_registry_offset + sizeof(ShmServiceRegistry);

    size_t offset = 0;
    for (const auto& entry : entries) {
        if (offset + 16 > reinterpret_cast<ShmHeader*>(shm_data_)->service_registry_size) {
            break;
        }

        // Serialize entry
        uint16_t svc_id = htons(entry.service_id);
        std::memcpy(sr_data + offset, &svc_id, 2);
        offset += 2;

        uint16_t inst_id = htons(entry.instance_id);
        std::memcpy(sr_data + offset, &inst_id, 2);
        offset += 2;

        sr_data[offset] = entry.major_version;
        offset += 1;

        uint32_t minor = htonl(entry.minor_version);
        std::memcpy(sr_data + offset, &minor, 4);
        offset += 4;

        uint32_t ttl = htonl(entry.ttl);
        std::memcpy(sr_data + offset, &ttl, 4);
        offset += 4;

        sr_data[offset] = entry.is_local ? 0x01 : 0x00;
        offset += 1;

        uint32_t ep_count = htonl(static_cast<uint32_t>(entry.endpoints.size()));
        std::memcpy(sr_data + offset, &ep_count, 4);
        offset += 4;

        for (const auto& ep : entry.endpoints) {
            if (offset + ep.address.length() + 4 > reinterpret_cast<ShmHeader*>(shm_data_)->service_registry_size) {
                break;
            }

            uint8_t addr_len = static_cast<uint8_t>(ep.address.length());
            sr_data[offset] = addr_len;
            offset += 1;

            std::memcpy(sr_data + offset, ep.address.c_str(), addr_len);
            offset += addr_len;

            uint16_t port = htons(ep.port);
            std::memcpy(sr_data + offset, &port, 2);
            offset += 2;

            sr_data[offset] = static_cast<uint8_t>(ep.protocol);
            offset += 1;
        }
    }

    sr->count = static_cast<uint32_t>(entries.size());
    unlock();
}

std::vector<ServiceRegistryEntry> ShmInterface::get_service_registry() const {
    std::vector<ServiceRegistryEntry> result;

    if (shm_data_ == nullptr) return result;

    // For server, return empty (uses local registry)
    if (is_server_) {
        return result;
    }

    const_cast<ShmInterface*>(this)->lock(1000);
    auto* sr = const_cast<ShmInterface*>(this)->get_service_registry_ptr();
    if (!sr) {
        const_cast<ShmInterface*>(this)->unlock();
        return result;
    }

    const uint8_t* sr_data = static_cast<const uint8_t*>(shm_data_) +
        reinterpret_cast<const ShmHeader*>(shm_data_)->service_registry_offset + sizeof(ShmServiceRegistry);

    size_t offset = 0;
    size_t max_offset = reinterpret_cast<const ShmHeader*>(shm_data_)->service_registry_size;

    for (uint32_t i = 0; i < sr->count; ++i) {
        if (offset + 16 > max_offset) break;

        ServiceRegistryEntry entry;

        std::memcpy(&entry.service_id, sr_data + offset, 2);
        entry.service_id = ntohs(entry.service_id);
        offset += 2;

        std::memcpy(&entry.instance_id, sr_data + offset, 2);
        entry.instance_id = ntohs(entry.instance_id);
        offset += 2;

        entry.major_version = sr_data[offset];
        offset += 1;

        std::memcpy(&entry.minor_version, sr_data + offset, 4);
        entry.minor_version = ntohl(entry.minor_version);
        offset += 4;

        std::memcpy(&entry.ttl, sr_data + offset, 4);
        entry.ttl = ntohl(entry.ttl);
        offset += 4;

        entry.is_local = (sr_data[offset] != 0x00);
        offset += 1;

        uint32_t ep_count = 0;
        std::memcpy(&ep_count, sr_data + offset, 4);
        ep_count = ntohl(ep_count);
        offset += 4;

        for (uint32_t j = 0; j < ep_count; ++j) {
            if (offset + 1 > max_offset) break;

            uint8_t addr_len = sr_data[offset];
            offset += 1;

            if (offset + addr_len + 3 > max_offset) break;

            msomeip::Endpoint ep;
            ep.address.assign(reinterpret_cast<const char*>(sr_data + offset), addr_len);
            offset += addr_len;

            std::memcpy(&ep.port, sr_data + offset, 2);
            ep.port = ntohs(ep.port);
            offset += 2;

            ep.protocol = static_cast<msomeip::IpProtocol>(sr_data[offset]);
            offset += 1;

            entry.endpoints.push_back(ep);
        }

        result.push_back(entry);
    }

    const_cast<ShmInterface*>(this)->unlock();
    return result;
}

void ShmInterface::notify() {
    if (shm_handle_ != nullptr) {
        shm_notify(shm_handle_);
    }
}

bool ShmInterface::wait(int timeout_ms) {
    if (shm_handle_ != nullptr) {
        return shm_wait(shm_handle_, timeout_ms) == SHM_OK;
    }
    return false;
}

void ShmInterface::consume_notify() {
    if (shm_handle_ != nullptr) {
        shm_consume_notify(shm_handle_);
    }
}

uint32_t ShmInterface::get_client_count() const {
    if (shm_handle_ == nullptr) return 0;
    uint32_t count = 0;
    shm_get_connection_count(shm_handle_, &count);
    return count;
}

bool ShmInterface::lock(int timeout_ms) {
    if (shm_handle_ == nullptr) return false;
    return shm_lock(shm_handle_, timeout_ms) == SHM_OK;
}

void ShmInterface::unlock() {
    if (shm_handle_ != nullptr) {
        shm_unlock(shm_handle_);
    }
}

}  // namespace mrouting
}  // namespace moss
