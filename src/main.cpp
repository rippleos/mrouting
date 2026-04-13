#include "mrouting/route_manager.h"
#include "mrouting/config.h"
#include <iostream>
#include <csignal>
#include <cstdlib>

namespace {
volatile std::sig_atomic_t g_running = 1;
}

void signal_handler(int signal) {
    if (signal == SIGINT || signal == SIGTERM) {
        g_running = 0;
    }
}

int main(int argc, char* argv[]) {
    std::cout << "MRouting - MOSS Routing Manager" << std::endl;
    std::cout << "Version: " << std::hex << mrouting::ROUTING_VERSION << std::endl;

    // Default configuration
    mrouting::RoutingConfig config;
    std::string config_path;

    // Parse command line arguments
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if ((arg == "-c" || arg == "--config") && i + 1 < argc) {
            config_path = argv[++i];
        } else if (arg == "-n" && i + 1 < argc) {
            config.shm_name = argv[++i];
        } else if (arg == "-h" || arg == "--help") {
            std::cout << "Usage: " << argv[0] << " [options]" << std::endl;
            std::cout << "Options:" << std::endl;
            std::cout << "  -c, --config <file>  Configuration file (YAML)" << std::endl;
            std::cout << "  -n <name>            Shared memory name (default: moss_routing)" << std::endl;
            std::cout << "  -h, --help           Show this help message" << std::endl;
            return 0;
        }
    }

    // Load configuration from file if specified
    if (!config_path.empty()) {
        if (!mrouting::RoutingConfig::load_from_file(config_path, config)) {
            std::cerr << "Warning: Failed to load config file, using defaults" << std::endl;
        } else {
            std::cout << "Loaded configuration from: " << config_path << std::endl;
        }
    }

    // Register signal handlers
    std::signal(SIGINT, signal_handler);
    std::signal(SIGTERM, signal_handler);

    // Create and initialize route manager
    mrouting::RouteManager route_manager;

    // Apply configuration
    route_manager.set_heartbeat_interval_ms(config.heartbeat_interval_ms);
    route_manager.set_heartbeat_max_miss(config.heartbeat_max_miss);

    if (!route_manager.init(config.shm_name, config.shm_size)) {
        std::cerr << "Failed to initialize RouteManager" << std::endl;
        return 1;
    }

    std::cout << "Shared memory created: " << config.shm_name << std::endl;
    std::cout << "Heartbeat interval: " << config.heartbeat_interval_ms << " ms" << std::endl;
    std::cout << "Heartbeat max miss: " << static_cast<int>(config.heartbeat_max_miss) << std::endl;

    // Start route manager
    if (!route_manager.start()) {
        std::cerr << "Failed to start RouteManager" << std::endl;
        return 1;
    }

    std::cout << "MRouting started successfully" << std::endl;
    std::cout << "Press Ctrl+C to stop..." << std::endl;

    // Main loop
    while (g_running) {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }

    std::cout << "Stopping MRouting..." << std::endl;

    // Stop route manager
    route_manager.stop();

    std::cout << "MRouting stopped" << std::endl;

    return 0;
}
