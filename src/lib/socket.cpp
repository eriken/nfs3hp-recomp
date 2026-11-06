#include <lib/socket.h>
#include <array>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <netinet/in.h>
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
    if (!isBound()) return;
    auto& local = players[m_player - 1];
    local.sockets.erase(m_port);
    if (local.sockets.empty()) {
        ::close(local.fd);
        local.fd = -1;
    }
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

x86::reg32 Socket::netToA(WinApplication* app, x86::reg32 address)
{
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
