#pragma once
#include <string>
#include <vector>
#include <cstdint>

// Small line-based TCP client or host. Never blocks after connecting.
class Net {
    intptr_t m_sock = -1;    // the other player
    intptr_t m_listen = -1;  // only when hosting
    std::string m_in, m_out;
public:
    ~Net() { close(); }
    bool open(std::string const& ip, int port);   // join a host or server
    bool listen(int port);                        // host: wait for one player
    bool active() const { return m_sock != -1 || m_listen != -1; }
    bool connected() const { return m_sock != -1; }
    void send(std::string const& line);
    std::vector<std::string> poll();              // also accepts a joining player
    void drop();                                  // disconnect the other player only
    void close();
    static std::string localIp();
};
