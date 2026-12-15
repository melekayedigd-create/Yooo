#include "net.hpp"
#ifdef _WIN32
  #define WIN32_LEAN_AND_MEAN
  #include <winsock2.h>
  #include <ws2tcpip.h>
  static bool wouldBlock() { return WSAGetLastError() == WSAEWOULDBLOCK; }
  static void closeSock(SOCKET s) { closesocket(s); }
#else
  #include <arpa/inet.h>
  #include <netinet/in.h>
  #include <netinet/tcp.h>
  #include <sys/socket.h>
  #include <sys/select.h>
  #include <fcntl.h>
  #include <unistd.h>
  #include <cerrno>
  using SOCKET = int;
  static bool wouldBlock() { return errno == EWOULDBLOCK || errno == EAGAIN; }
  static void closeSock(SOCKET s) { ::close(s); }
#endif
#ifndef MSG_NOSIGNAL
  #define MSG_NOSIGNAL 0
#endif

static void startup() {
#ifdef _WIN32
    static bool done = false;
    if (!done) { WSADATA d; WSAStartup(MAKEWORD(2, 2), &d); done = true; }
#endif
}

static bool valid(SOCKET s) { return static_cast<intptr_t>(s) != -1; }

static void nonBlocking(SOCKET s) {
#ifdef _WIN32
    u_long on = 1;
    ioctlsocket(s, FIONBIO, &on);
#else
    fcntl(s, F_SETFL, fcntl(s, F_GETFL, 0) | O_NONBLOCK);
#endif
}

// Settings every player connection needs
static void prepare(SOCKET s) {
    nonBlocking(s);
#ifdef SO_NOSIGPIPE
    int yes = 1;
    setsockopt(s, SOL_SOCKET, SO_NOSIGPIPE, &yes, sizeof(yes));
#endif
    int one = 1;
    setsockopt(s, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<char*>(&one), sizeof(one));
}

bool Net::open(std::string const& ip, int port) {
    close();
    startup();
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(static_cast<unsigned short>(port));
    if (inet_pton(AF_INET, ip.c_str(), &addr.sin_addr) != 1) return false;
    SOCKET s = socket(AF_INET, SOCK_STREAM, 0);
    if (!valid(s)) return false;
    prepare(s);
    ::connect(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr));
    fd_set w;
    FD_ZERO(&w);
    FD_SET(s, &w);
    timeval tv{2, 0};
    int err = 0;
    socklen_t len = sizeof(err);
    if (select(static_cast<int>(s) + 1, nullptr, &w, nullptr, &tv) <= 0 ||
        getsockopt(s, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&err), &len) != 0 || err) {
        closeSock(s);
        return false;
    }
    m_sock = static_cast<intptr_t>(s);
    return true;
}

bool Net::listen(int port) {
    close();
    startup();
    SOCKET s = socket(AF_INET, SOCK_STREAM, 0);
    if (!valid(s)) return false;
#ifndef _WIN32
    int yes = 1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
#endif
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons(static_cast<unsigned short>(port));
    if (::bind(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0 || ::listen(s, 1) != 0) {
        closeSock(s);
        return false;
    }
    nonBlocking(s);
    m_listen = static_cast<intptr_t>(s);
    return true;
}

void Net::send(std::string const& line) {
    if (!connected()) return;
    m_out += line + "\n";
    auto n = ::send(static_cast<SOCKET>(m_sock), m_out.data(), static_cast<int>(m_out.size()), MSG_NOSIGNAL);
    if (n > 0) m_out.erase(0, n);
    else if (n < 0 && !wouldBlock()) drop();
}

std::vector<std::string> Net::poll() {
    std::vector<std::string> lines;
    if (m_sock == -1 && m_listen != -1) {
        SOCKET c = accept(static_cast<SOCKET>(m_listen), nullptr, nullptr);
        if (valid(c)) {
            prepare(c);
            m_sock = static_cast<intptr_t>(c);
            m_in.clear();
            m_out.clear();
        }
    }
    char buf[2048];
    while (connected()) {
        auto n = recv(static_cast<SOCKET>(m_sock), buf, sizeof(buf), 0);
        if (n > 0) m_in.append(buf, n);
        else {
            if (n == 0 || !wouldBlock()) drop();
            break;
        }
    }
    size_t end;
    while ((end = m_in.find('\n')) != std::string::npos) {
        lines.push_back(m_in.substr(0, end));
        m_in.erase(0, end + 1);
    }
    return lines;
}

void Net::drop() {
    if (m_sock != -1) closeSock(static_cast<SOCKET>(m_sock));
    m_sock = -1;
    m_out.clear();
}

void Net::close() {
    drop();
    if (m_listen != -1) closeSock(static_cast<SOCKET>(m_listen));
    m_listen = -1;
}

// The address of this device on its network (nothing is sent)
std::string Net::localIp() {
    startup();
    std::string result;
    SOCKET s = socket(AF_INET, SOCK_DGRAM, 0);
    if (!valid(s)) return result;
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons(53);
    inet_pton(AF_INET, "8.8.8.8", &a.sin_addr);
    if (::connect(s, reinterpret_cast<sockaddr*>(&a), sizeof(a)) == 0) {
        sockaddr_in me{};
        socklen_t len = sizeof(me);
        char text[64] = {};
        if (getsockname(s, reinterpret_cast<sockaddr*>(&me), &len) == 0 &&
            inet_ntop(AF_INET, &me.sin_addr, text, sizeof(text))) result = text;
    }
    closeSock(s);
    return result;
}
