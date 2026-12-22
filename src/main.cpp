#include "node.hpp"

#include <csignal>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

static dtxkv::KVNode* g_node = nullptr;

void handle_signal(int) {
    if (g_node) g_node->stop();
}

std::vector<int> parse_ports(const std::string& s) {
    std::vector<int> ports;
    std::stringstream ss(s);
    std::string tok;
    while (std::getline(ss, tok, ',')) {
        if (!tok.empty()) ports.push_back(std::stoi(tok));
    }
    return ports;
}

int main(int argc, char* argv[]) {
    int id = 0;
    std::string ports_str = "9001,9002,9003,9004";
    std::string snap_dir  = "snapshots";
    std::string log_dir   = "logs";
    bool recover = false;

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--id" && i + 1 < argc) {
            id = std::stoi(argv[++i]);
        } else if (arg == "--ports" && i + 1 < argc) {
            ports_str = argv[++i];
        } else if (arg == "--snap-dir" && i + 1 < argc) {
            snap_dir = argv[++i];
        } else if (arg == "--log-dir" && i + 1 < argc) {
            log_dir = argv[++i];
        } else if (arg == "--recover") {
            recover = true;
        }
    }

    auto ports = parse_ports(ports_str);
    if (id < 0 || id >= static_cast<int>(ports.size())) {
        std::cerr << "Invalid node id " << id << " for " << ports.size() << " ports\n";
        return 1;
    }

    dtxkv::KVNode node(id, ports, snap_dir, log_dir, recover);
    g_node = &node;
    std::signal(SIGINT, handle_signal);
    std::signal(SIGTERM, handle_signal);

    node.run();
    return 0;
}
