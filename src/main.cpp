#include "mrouting/route_manager.h"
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

    // Default shared memory name
    std::string shm_name = "mrouting_shm";

    // Parse command line arguments
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "-n" && i + 1 < argc) {
            shm_name = argv[++i];
        } else if (arg == "-h" || arg == "--help") {
            std::cout << "Usage: " << argv[0] << " [options]" << std::endl;
            std::cout << "Options:" << std::endl;
            std::cout << "  -n <name>    Shared memory name (default: mrouting_shm)" << std::endl;
            std::cout << "  -h, --help   Show this help message" << std::endl;
            return 0;
        }
    }

    // Register signal handlers
    std::signal(SIGINT, signal_handler);
    std::signal(SIGTERM, signal_handler);

    // Create and initialize route manager
    mrouting::RouteManager route_manager;

    if (!route_manager.init(shm_name, mrouting::DEFAULT_SHM_SIZE)) {
        std::cerr << "Failed to initialize RouteManager" << std::endl;
        return 1;
    }

    std::cout << "Shared memory created: " << shm_name << std::endl;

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
