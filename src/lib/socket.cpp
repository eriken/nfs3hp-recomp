#include <lib/socket.h>
#include <arpa/inet.h>
#include <array>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

namespace win32
{

static MemMap* s_netToABuffer;

// Experimental two-player transport, confined to the host. IPX socket
// numbers are carried in the datagram prefix in their original byte order.
static constexpr unsigned basePort = 45130;
static constexpr int maxPayload = 1600;
static constexpr x86::reg64 broadcastNode = 0xffffffffffffULL;

// Each game instance has one UDP endpoint and may bind several guest sockets.
struct PlayerEndpoint {
    int fd = -1;
    std::map<x86::reg16, Socket*> sockets;
};
static std::array<PlayerEndpoint, 2> players;

static ::sockaddr_in endpoint(unsigned player)
{
    ::sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = htons(basePort + player);
    return address;
}

x86::reg64 Socket::playerNode(unsigned player)
{
    return 0x0053464e02ULL | (x86::reg64(player) << 40);
}

Socket::Socket(unsigned player)
    : m_player(player), m_node(playerNode(player))
{
}

Socket::~Socket()
{
    if (isTcp()) {
        ::close(m_fd);
        return;
    }
    if (!isBound()) return;
    auto& local = players[m_player - 1];
    local.sockets.erase(m_port);
    if (local.sockets.empty()) {
        ::close(local.fd);
        local.fd = -1;
    }
}

Socket::Socket(int fd, Transport)
    : m_fd(fd), m_player(0), m_node(0)
{
}

static int configureTcp(int fd)
{
    if (fd < 0) return -errno;
    if (::fcntl(fd, F_SETFL, O_NONBLOCK) == 0) {
#ifdef SO_NOSIGPIPE
        const int enabled = 1;
        if (::setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &enabled, sizeof(enabled)) == 0)
            return 0;
#else
        return 0;
#endif
    }
    const int error = -errno;
    ::close(fd);
    return error;
}

Socket* Socket::openTcp(int& error)
{
    const int fd = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    error = configureTcp(fd);
    return error == 0 ? new Socket(fd, Transport::Tcp) : nullptr;
}

static ::sockaddr_in tcpAddress(x86::reg32 ip, x86::reg16 port)
{
    ::sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = ip;
    address.sin_port = port;
    return address;
}

int Socket::tcpBind(x86::reg16 port)
{
    const char* configured = SDL_getenv("NFS3HP_TCP_ADDRESS");
    const auto ip = configured ? parseIPv4(configured) : htonl(INADDR_LOOPBACK);
    if (!ip || ip == 0xffffffff) return -EINVAL;
    const auto address = tcpAddress(ip, port);
    return ::bind(m_fd, reinterpret_cast<const ::sockaddr*>(&address), sizeof(address)) < 0 ? -errno : 0;
}

int Socket::tcpName(x86::reg32& ip, x86::reg16& port)
{
    ::sockaddr_in address{};
    socklen_t size = sizeof(address);
    if (::getsockname(m_fd, reinterpret_cast<::sockaddr*>(&address), &size) < 0) return -errno;
    ip = address.sin_addr.s_addr;
    port = address.sin_port;
    return 0;
}

int Socket::tcpConnect(x86::reg32 ip, x86::reg16 port)
{
    if (!SDL_getenv("NFS3HP_TCP_ADDRESS") && (ntohl(ip) >> 24) != 127)
        return -EHOSTUNREACH;
    const auto address = tcpAddress(ip, port);
    return ::connect(m_fd, reinterpret_cast<const ::sockaddr*>(&address), sizeof(address)) < 0 ? -errno : 0;
}

int Socket::tcpListen(int backlog)
{
    return ::listen(m_fd, backlog) < 0 ? -errno : 0;
}

Socket* Socket::tcpAccept(x86::reg32& ip, x86::reg16& port, int& error)
{
    ::sockaddr_in address{};
    socklen_t size = sizeof(address);
    const int fd = ::accept(m_fd, reinterpret_cast<::sockaddr*>(&address), &size);
    error = configureTcp(fd);
    if (error < 0) return nullptr;
    ip = address.sin_addr.s_addr;
    port = address.sin_port;
    auto* socket = new Socket(fd, Transport::Tcp);
    socket->nonblocking = nonblocking;
    return socket;
}

int Socket::tcpShutdown(int how)
{
    return ::shutdown(m_fd, how) < 0 ? -errno : 0;
}

int Socket::tcpTransfer(char* receive, const char* send, int size, bool reading, bool peek)
{
#ifdef MSG_NOSIGNAL
    constexpr int sendFlags = MSG_NOSIGNAL;
#else
    constexpr int sendFlags = 0;
#endif
    const auto result = reading ? ::recv(m_fd, receive, size, peek ? MSG_PEEK : 0) : ::send(m_fd, send, size, sendFlags);
    return result < 0 ? -errno : int(result);
}

int Socket::tcpOption(int level, int name, int value)
{
    int nativeLevel = IPPROTO_TCP;
    int nativeName = TCP_NODELAY;
    if (level == 0xffff) {
        nativeLevel = SOL_SOCKET;
        switch (name) {
        case 4: nativeName = SO_REUSEADDR; break;
        case 8: nativeName = SO_KEEPALIVE; break;
        case 0x1001: nativeName = SO_SNDBUF; break;
        case 0x1002: nativeName = SO_RCVBUF; break;
        default: return -ENOPROTOOPT;
        }
    } else if (level != 6 || name != 1) {
        return -ENOPROTOOPT;
    }
    return ::setsockopt(m_fd, nativeLevel, nativeName, &value, sizeof(value)) < 0 ? -errno : 0;
}

bool Socket::tcpReady(unsigned kind) const
{
    constexpr short events[] = {POLLIN, POLLOUT, POLLERR};
    pollfd fd{m_fd, events[kind], 0};
    if (::poll(&fd, 1, 0) <= 0) return false;
    if (kind == 0) return fd.revents & (POLLIN | POLLHUP);
    if (kind == 1) return (fd.revents & POLLOUT) && !(fd.revents & POLLERR);
    return fd.revents & POLLERR;
}

int Socket::bind(x86::reg16 port)
{
    if (isBound() || m_player < 1 || m_player > 2) return -EINVAL;
    auto& local = players[m_player - 1];
    if (!port) {
        for (unsigned candidate = 0x4000; candidate < 0x8000; ++candidate) {
            const auto guestPort = htons(candidate);
            if (!local.sockets.count(guestPort)) {
                port = guestPort;
                break;
            }
        }
        if (!port) return -EADDRINUSE;
    }
    if (local.sockets.count(port)) return -EADDRINUSE;
    if (local.fd < 0) {
        const int fd = ::socket(AF_INET, SOCK_DGRAM, 0);
        if (fd < 0) return -errno;
        const auto address = endpoint(m_player);
        if (::fcntl(fd, F_SETFL, O_NONBLOCK) < 0 ||
            ::fcntl(fd, F_SETFD, FD_CLOEXEC) < 0 ||
            ::bind(fd, reinterpret_cast<const ::sockaddr*>(&address), sizeof(address)) < 0) {
            const int error = errno;
            ::close(fd);
            return -error;
        }
        local.fd = fd;
    }
    local.sockets.emplace(port, this);
    m_port = port;
    SDL_Log("IPX loopback player %u bound to UDP port %u (guest socket %u)",
            m_player, basePort + m_player, unsigned(ntohs(port)));
    return 0;
}

int Socket::sendTo(const char* data, int size, x86::reg64 node, x86::reg16 port)
{
    if (!isBound()) return -EINVAL;
    if (size < 0 || size > maxPayload) return -EMSGSIZE;
    unsigned destination = 3 - m_player;
    if (node == m_node) destination = m_player;
    else if (node != broadcastNode && node != playerNode(destination)) return -EHOSTUNREACH;

    std::array<char, maxPayload + 4> packet;
    std::memcpy(packet.data(), &m_port, 2);
    std::memcpy(packet.data() + 2, &port, 2);
    if (size) std::memcpy(packet.data() + 4, data, size);
    const auto address = endpoint(destination);
    const auto sent = ::sendto(players[m_player - 1].fd, packet.data(), size + 4, 0,
                              reinterpret_cast<const ::sockaddr*>(&address), sizeof(address));
    return sent < 0 ? -errno : int(sent) - 4;
}

int Socket::pollIncoming()
{
    if (!isBound()) return -EINVAL;
    auto& local = players[m_player - 1];
    // Drain a bounded batch and route datagrams to the guest socket that owns
    // the destination port, even if a different guest worker reads UDP first.
    for (int i = 0; m_incoming.empty() && i < 64; ++i) {
        std::array<char, maxPayload + 5> packet;
        ::sockaddr_in address{};
        socklen_t length = sizeof(address);
        const auto received = ::recvfrom(local.fd, packet.data(), packet.size(), 0,
                                         reinterpret_cast<::sockaddr*>(&address), &length);
        if (received < 0) return -errno;
        const int player = int(ntohs(address.sin_port)) - int(basePort);
        if (received < 4 || received > maxPayload + 4 || player < 1 || player > 2 ||
            address.sin_addr.s_addr != htonl(INADDR_LOOPBACK)) continue;

        x86::reg16 source, destination;
        std::memcpy(&source, packet.data(), 2);
        std::memcpy(&destination, packet.data() + 2, 2);
        const auto socket = local.sockets.find(destination);
        if (socket == local.sockets.end()) continue;
        auto& queue = socket->second->m_incoming;
        if (queue.size() < 64)
            queue.push_back({playerNode(unsigned(player)), source,
                             {packet.data() + 4, packet.data() + received}});
    }
    return m_incoming.empty() ? -EAGAIN : 0;
}

bool Socket::readable()
{
    return pollIncoming() == 0;
}

int Socket::receiveFrom(char* data, int size, x86::reg64& node, x86::reg16& port)
{
    const int result = pollIncoming();
    if (result < 0) return result;
    auto packet = std::move(m_incoming.front());
    m_incoming.pop_front();
    if (packet.payload.size() > unsigned(size)) return -EMSGSIZE;
    node = packet.node;
    port = packet.port;
    if (!packet.payload.empty()) std::memcpy(data, packet.payload.data(), packet.payload.size());
    return int(packet.payload.size());
}

x86::reg32 Socket::parseIPv4(const char* address)
{
    ::in_addr parsed{};
    return address && ::inet_pton(AF_INET, address, &parsed) == 1 ? parsed.s_addr : 0xffffffff;
}

x86::reg32 Socket::netToA(WinApplication* app, x86::reg32 address)
{
    init();
    char* buffer = &app->getMemory<char>(s_netToABuffer->getBlockStart());
    snprintf(buffer, 16, "%d.%d.%d.%d", address & 0xff, (address >> 8) & 0xff, (address >> 16) & 0xff, address >> 24);
    return s_netToABuffer->getBlockStart();
}

void Socket::init()
{
    if (!s_netToABuffer) s_netToABuffer = new MemMap(4096);
}

void Socket::fini()
{
    delete s_netToABuffer;
    s_netToABuffer = nullptr;
}

}
