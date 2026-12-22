#include "protocol.hpp"

#include <iostream>
#include <string>

int main(int argc, char* argv[]) {
    if (argc < 3) {
        std::cerr << "Usage: ./kv_client <port> <CMD> [key] [val] [vclock] [tx_id] [extra]\n";
        std::cerr << "CMDs: PING, STATUS, PUT, GET, SNAP, LOCK, UNLOCK, CRASH\n";
        return 1;
    }

    int port = std::stoi(argv[1]);
    std::string cmd = argv[2];

    dtxkv::Message m;
    m.src_node = -1;

    if (cmd == "PING") {
        m.type = dtxkv::MsgType::PING;
    } else if (cmd == "STATUS") {
        m.type = dtxkv::MsgType::STATUS;
    } else if (cmd == "PUT") {
        m.type = dtxkv::MsgType::PUT;
        if (argc > 3) m.key    = argv[3];
        if (argc > 4) m.value  = argv[4];
        if (argc > 5) m.vclock = argv[5];
        if (argc > 6) m.extra  = argv[6];
    } else if (cmd == "GET") {
        m.type = dtxkv::MsgType::GET;
        if (argc > 3) m.key = argv[3];
    } else if (cmd == "SNAP") {
        m.type = dtxkv::MsgType::SNAP_REQ;
        if (argc > 3) m.key = argv[3];
    } else if (cmd == "LOCK") {
        m.type = dtxkv::MsgType::TX_LOCK_REQ;
        if (argc > 3) m.tx_id = argv[3];
        if (argc > 4) m.key   = argv[4];
    } else if (cmd == "UNLOCK") {
        m.type = dtxkv::MsgType::TX_UNLOCK;
        if (argc > 3) m.tx_id = argv[3];
    } else if (cmd == "CRASH") {
        m.type = dtxkv::MsgType::CRASH;
    } else {
        std::cerr << "Unknown command: " << cmd << "\n";
        return 1;
    }

    int fd = dtxkv::connect_tcp("127.0.0.1", port);
    if (fd < 0) {
        std::cerr << "ERROR: cannot connect to 127.0.0.1:" << port << "\n";
        return 2;
    }

    dtxkv::send_all(fd, m.serialize());
    std::string line;
    if (dtxkv::recv_line(fd, line)) {
        std::cout << line << std::endl;
    }
    ::close(fd);
    return 0;
}
