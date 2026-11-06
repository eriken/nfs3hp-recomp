#include <winapi/wsock32.h>
#include <x86.h>
#include <lib/socket.h>
#include <cerrno>
#include <cstring>


namespace win32 { namespace wsock32
{

static constexpr int tcpFamily = 2;
static constexpr int tcpAddressSize = 16;
static constexpr x86::reg32 loopbackAddress = 0x0100007f;
static constexpr int ipxFamily = 6;
static constexpr int ipxProtocol = 1000;
static constexpr int ipxAddressSize = 14;
static thread_local int lastSocketError = 0;

static unsigned loopbackPlayer()
{
    const char* value = SDL_getenv("NFS3HP_IPX_PLAYER");
    if (value && value[0] && !value[1] && (value[0] == '1' || value[0] == '2'))
        return unsigned(value[0] - '0');
    return 0;
}

static int socketError(int code)
{
    lastSocketError = code;
    return -1;
}

static int socketResult(int result)
{
    if (result >= 0) return result;
    switch (-result) {
    case EAGAIN: return socketError(10035); // WSAEWOULDBLOCK
    case EINPROGRESS: return socketError(10035);
    case EALREADY: return socketError(10037);
    case EISCONN: return socketError(10056);
    case ENOTCONN: return socketError(10057);
    case ECONNREFUSED: return socketError(10061);
    case EPIPE: return socketError(10058);
    case ECONNRESET: return socketError(10054);
    case ENOPROTOOPT: return socketError(10042);
    case EINVAL: return socketError(10022);
    case EADDRINUSE: return socketError(10048);
    case EMSGSIZE: return socketError(10040);
    case EHOSTUNREACH: return socketError(10065);
    default: return socketError(10050);
    }
}

static Socket* socketResource(WinApplication* app, SOCKET handle)
{
    return dynamic_cast<Socket*>(app->getResource(handle));
}

static void writeIpxAddress(sockaddr* name, x86::reg32 network, x86::reg64 node, x86::reg16 port)
{
    name->sa_family = ipxFamily;
    std::memcpy(name->sa_data, &network, 4);
    std::memcpy(name->sa_data + 4, &node, 6);
    std::memcpy(name->sa_data + 10, &port, 2);
}

static void writeTcpAddress(sockaddr* name, x86::reg32 ip, x86::reg16 port)
{
    *name = {};
    name->sa_family = tcpFamily;
    std::memcpy(name->sa_data, &port, sizeof(port));
    std::memcpy(name->sa_data + 2, &ip, sizeof(ip));
}

enum SocketLevel
{
    SOL_SOCKET = 0xffff
};

enum SocketOption
{
    SO_DEBUG                    = 0x0001,
    SO_ACCEPTCONN               = 0x0002,
    SO_REUSEADDR                = 0x0004,
    SO_KEEPALIVE                = 0x0008,
    SO_DONTROUTE                = 0x0010,
    SO_BROADCAST                = 0x0020,
    SO_USELOOPBACK              = 0x0040,
    SO_LINGER                   = 0x0080,
    SO_OOBINLINE                = 0x0100,
    SO_DONTLINGER               = ~SO_LINGER,

    SO_SNDBUF                   = 0x1001,
    SO_RCVBUF                   = 0x1002,
    SO_SNDLOWAT                 = 0x1003,
    SO_RCVLOWAT                 = 0x1004,
    SO_SNDTIMEO                 = 0x1005,
    SO_RCVTIMEO                 = 0x1006,
    SO_ERROR                    = 0x1007,
    SO_TYPE                     = 0x1008,

    IPX_PTYPE                   = 0x4000,
    IPX_FILTERPTYPE             = 0x4001,
    IPX_DSTYPE                  = 0x4002,
    IPX_STOPFILTERPTYPE         = 0x4003,
    IPX_EXTENDED_ADDRESS        = 0x4004,
    IPX_RECVHDR                 = 0x4005,
    IPX_MAXSIZE                 = 0x4006,
    IPX_ADDRESS                 = 0x4007,
    IPX_GETNETINFO              = 0x4008,
    IPX_GETNETINFO_NORIP        = 0x4009,
    IPX_SPXGETCONNECTIONSTATUS  = 0x400b,
    IPX_ADDRESS_NOTIFY          = 0x400c,
    IPX_MAX_ADAPTER_NUM         = 0x400d,
    IPX_RERIPNETNUMBER          = 0x400e,
    IPX_RECEIVE_BROADCAST       = 0x400f,
    IPX_IMMEDIATESPXACK         = 0x4010,

    SO_CONNDATA                 = 0x7000,
    SO_CONNOPT                  = 0x7001,
    SO_DISCDATA                 = 0x7002,
    SO_DISCOPT                  = 0x7003,
    SO_CONNDATALEN              = 0x7004,
    SO_CONNOPTLEN               = 0x7005,
    SO_DISCDATALEN              = 0x7006,
    SO_DISCOPTLEN               = 0x7007,

    SO_OPENTYPE                 = 0x7008,

    SO_SYNCHRONOUS_ALERT        = 0x10,
    SO_SYNCHRONOUS_NONALERT     = 0x20,

    SO_MAXDG                    = 0x7009,
    SO_MAXPATHDG                = 0x700A,
    SO_UPDATE_ACCEPT_CONTEXT    = 0x700B,
    SO_CONNECT_TIME             = 0x700C
};

int select(WinApplication* app, x86::CPU& cpu, int nfds,
           fd_set* readfds, fd_set* writefds, fd_set* exceptfds,
           const timeval *timeout)
{
    NFS2_USE(nfds);
    if ((!readfds && !writefds && !exceptfds) ||
        (timeout && (timeout->tv_sec < 0 || timeout->tv_usec < 0 || timeout->tv_usec >= 1000000)))
        return socketError(10022);
    fd_set* const sets[] = {readfds, writefds, exceptfds};
    for (const auto* set : sets) {
        if (set && set->fd_count > FD_SETSIZE_WSA) return socketError(10022);
    }
    const auto start = SDL_GetTicksNS();
    const auto wait = timeout ? Uint64(timeout->tv_sec) * 1000000000 +
                                Uint64(timeout->tv_usec) * 1000 : 0;
    while (!cpu.terminate) {
        fd_set ready[3]{};
        int count = 0;
        for (unsigned i = 0; i < 3; ++i) {
            const auto* set = sets[i];
            if (!set) continue;
            for (unsigned j = 0; j < set->fd_count; ++j) {
                const SOCKET handle = set->fd_array[j];
                auto* socket = socketResource(app, handle);
                if (!socket) return socketError(10038);
                const bool isReady = socket->isTcp() ? socket->tcpReady(i)
                    : (i == 0 && socket->readable()) || (i == 1 && socket->isBound());
                if (isReady) {
                    ready[i].fd_array[ready[i].fd_count++] = handle;
                    ++count;
                }
            }
        }
        if (count || (timeout && SDL_GetTicksNS() - start >= wait)) {
            for (unsigned i = 0; i < 3; ++i) {
                if (sets[i]) *sets[i] = ready[i];
            }
            return count;
        }
        app->unlockContext(cpu);
        SDL_Delay(1);
        app->lockContext(cpu);
    }
    return socketError(10004);
}

int sendto(WinApplication* app, x86::CPU& cpu, SOCKET s, const char* buf, int len,
           int flags, const sockaddr* to, int tolen)
{
    NFS2_USE(cpu);
    auto* socket = socketResource(app, s);
    if (!socket) return socketError(10038);
    if (socket->isTcp()) return socketError(10045);
    if (!to || tolen < ipxAddressSize || (!buf && len)) return socketError(10014);
    if (to->sa_family != ipxFamily) return socketError(10047);
    if (flags || len < 0) return socketError(10022);
    x86::reg64 node = 0;
    x86::reg16 port = 0;
    std::memcpy(&node, to->sa_data + 4, 6);
    std::memcpy(&port, to->sa_data + 10, 2);
    return socketResult(socket->sendTo(buf, len, node, port));
}

int getsockname(WinApplication* app, x86::CPU& cpu,
                SOCKET s, sockaddr* name, int* namelen)
{
    NFS2_USE(cpu);
    auto* socket = socketResource(app, s);
    if (!socket) return socketError(10038);
    if (!name || !namelen || *namelen < ipxAddressSize) return socketError(10014);
    if (socket->isTcp()) {
        if (*namelen < tcpAddressSize) return socketError(10014);
        x86::reg16 port;
        x86::reg32 ip;
        const int result = socket->tcpName(ip, port);
        if (result < 0) return socketResult(result);
        writeTcpAddress(name, ip, port);
        *namelen = tcpAddressSize;
        return 0;
    }
    if (!socket->isBound()) return socketError(10022);
    writeIpxAddress(name, socket->getAddress(), socket->getNode(), socket->getPort());
    *namelen = ipxAddressSize;
    return 0;
}

int bind(WinApplication* app, x86::CPU& cpu,
         SOCKET s, const sockaddr* name, int namelen)
{
    NFS2_USE(cpu);
    auto* socket = socketResource(app, s);
    if (!socket) return socketError(10038);
    if (!name || namelen < ipxAddressSize) return socketError(10014);
    if (socket->isTcp()) {
        if (namelen < tcpAddressSize) return socketError(10014);
        if (name->sa_family != tcpFamily) return socketError(10047);
        x86::reg16 port;
        std::memcpy(&port, name->sa_data, sizeof(port));
        return socketResult(socket->tcpBind(port));
    }
    if (name->sa_family != ipxFamily) return socketError(10047);
    x86::reg16 port;
    std::memcpy(&port, name->sa_data + 10, 2);
    return socketResult(socket->bind(port));
}

unsigned short htons(WinApplication* app, x86::CPU& cpu, unsigned short hostshort)
{
    NFS2_USE(app);
    NFS2_USE(cpu);
    return (hostshort >> 8) | (hostshort << 8);
}

unsigned short ntohs(WinApplication* app, x86::CPU& cpu, unsigned short netshort)
{
    NFS2_USE(app);
    NFS2_USE(cpu);
    return (netshort >> 8) | (netshort << 8);
}

unsigned long inet_addr(WinApplication* app, x86::CPU& cpu, const char *cp)
{
    NFS2_USE(app);
    NFS2_USE(cpu);
    return Socket::parseIPv4(cp);
}

Packed<char> inet_ntoa(WinApplication* app, x86::CPU& cpu, x86::reg32 in)
{
    NFS2_USE(app);
    NFS2_USE(cpu);
    return Packed<char>(Socket::netToA(app, in));
}

int gethostname(WinApplication* app, x86::CPU& cpu, char *name, int namelen)
{
    NFS2_USE(app);
    NFS2_USE(cpu);
    constexpr char localName[] = "localhost";
    if (!name || namelen < int(sizeof(localName))) return socketError(10014);
    std::memcpy(name, localName, sizeof(localName));
    return 0;
}

int setsockopt(WinApplication* app, x86::CPU& cpu,
               SOCKET s, int level, int optname, const char *optval, int optlen)
{
    NFS2_USE(cpu);
    auto* socket = socketResource(app, s);
    if (!socket) return socketError(10038);
    if (!optval || optlen < 4) return socketError(10014);
    if (socket->isTcp()) {
        int value;
        std::memcpy(&value, optval, sizeof(value));
        return socketResult(socket->tcpOption(level, optname, value));
    }
    // Loopback sends use unicast UDP even for guest IPX broadcasts.
    if (level == SOL_SOCKET && optname == SO_BROADCAST) return 0;
    if ((level == SOL_SOCKET || level == ipxProtocol) && optname == IPX_RECEIVE_BROADCAST)
        return 0;
    return socketError(10042);
}

int closesocket(WinApplication* app, x86::CPU& cpu, SOCKET s)
{
    NFS2_USE(cpu);
    if (!socketResource(app, s)) return socketError(10038);
    app->freeResource(s);
    return 0;
}

SOCKET socket(WinApplication* app, x86::CPU& cpu, int af, int type, int protocol)
{
    NFS2_USE(cpu);
    if (SDL_getenv("NFS3HP_TCP_LOOPBACK") && af == tcpFamily && type == 1 &&
        (protocol == 0 || protocol == 6)) {
        int error;
        auto* tcp = Socket::openTcp(error);
        return tcp ? app->allocateResource(tcp) : SOCKET(socketResult(error));
    }
    if (af != ipxFamily || type != 2 || protocol != ipxProtocol)
        return SOCKET(socketError(10043));
    const unsigned player = loopbackPlayer();
    if (!player) return SOCKET(socketError(10050));
    return app->allocateResource(new Socket(player));
}

int WSACleanup(WinApplication* app, x86::CPU& cpu)
{
    NFS2_USE(app);
    NFS2_USE(cpu);
    Socket::fini();
    return 0;
}

int WSAStartup(WinApplication* app, x86::CPU& cpu, WORD wVersionRequired, LPWSADATA lpWSAData)
{
    NFS2_USE(app);
    NFS2_USE(cpu);
    if (!loopbackPlayer() && !SDL_getenv("NFS3HP_TCP_LOOPBACK")) return 10091; // WSASYSNOTREADY
    if (!lpWSAData) return 10014;
    if (wVersionRequired != 0x0101) return 10092;
    lpWSAData->lpVendorInfo = Packed<char>();
    lpWSAData->szDescription[0] = 0;
    lpWSAData->szSystemStatus[0] = 0;
    lpWSAData->wVersion = 0x0101;
    lpWSAData->wHighVersion = 0x0101;
    lpWSAData->iMaxSockets = 64;
    lpWSAData->iMaxUdpDg = 1600;
    Socket::init();
    return 0;
}

int recvfrom(WinApplication* app, x86::CPU& cpu, SOCKET s, char* buf, int len,
             int flags, sockaddr* from, int* fromlen)
{
    if ((!buf && len) || (from && (!fromlen || *fromlen < ipxAddressSize)))
        return socketError(10014);
    if (flags || len < 0) return socketError(10022);
    while (!cpu.terminate) {
        auto* socket = socketResource(app, s);
        if (!socket) return socketError(10038);
        if (socket->isTcp()) return socketError(10045);
        x86::reg64 node = 0;
        x86::reg16 port = 0;
        const int result = socket->receiveFrom(buf, len, node, port);
        if (result >= 0 && from) {
            writeIpxAddress(from, 0, node, port);
            *fromlen = ipxAddressSize;
        }
        if (result != -EAGAIN || socket->nonblocking) return socketResult(result);
        // The guest receiver is a worker thread. Let the main game thread run
        // and recheck the handle after waking, since the menu may close it.
        app->unlockContext(cpu);
        SDL_Delay(2);
        app->lockContext(cpu);
    }
    return socketError(10004);
}

Packed<hostent> gethostbyname(WinApplication* app, x86::CPU& cpu, const char *name)
{
    NFS2_USE(cpu);
    if (!name || std::strcmp(name, "localhost") != 0) {
        socketError(11001); // WSAHOST_NOT_FOUND
        return Packed<hostent>();
    }
    // Store Winsock's 32-bit pointers in guest memory.
    const x86::reg32 base = Socket::netToA(app, loopbackAddress) + 32;
    struct LocalHostEntry {
        x86::reg32 name;
        x86::reg32 aliases;
        x86::reg16 family;
        x86::reg16 length;
        x86::reg32 addresses;
        x86::reg32 addressList[2];
        x86::reg32 address;
        char hostname[10];
    };
    const LocalHostEntry entry{
        base + x86::reg32(offsetof(LocalHostEntry, hostname)),
        base + x86::reg32(offsetof(LocalHostEntry, addressList) + sizeof(x86::reg32)),
        tcpFamily, 4,
        base + x86::reg32(offsetof(LocalHostEntry, addressList)),
        {base + x86::reg32(offsetof(LocalHostEntry, address)), 0},
        loopbackAddress, "localhost"
    };
    app->getMemory<LocalHostEntry>(base) = entry;
    return Packed<hostent>(base);
}

int ioctlsocket(WinApplication* app, x86::CPU& cpu, SOCKET s,
                x86::sreg32 cmd, x86::reg32* argp)
{
    NFS2_USE(cpu);
    auto* socket = socketResource(app, s);
    if (!socket) return socketError(10038);
    if (!argp) return socketError(10014);
    if (x86::reg32(cmd) != 0x8004667e) return socketError(10022); // FIONBIO
    socket->nonblocking = *argp != 0;
    return 0;
}

int listen(WinApplication* app, x86::CPU& cpu, SOCKET s, int backlog)
{
    NFS2_USE(cpu);
    auto* socket = socketResource(app, s);
    return socket && socket->isTcp() ? socketResult(socket->tcpListen(backlog)) : socketError(10038);
}

int shutdown(WinApplication* app, x86::CPU& cpu, SOCKET s, int how)
{
    NFS2_USE(cpu);
    auto* socket = socketResource(app, s);
    return socket && socket->isTcp() ? socketResult(socket->tcpShutdown(how)) : socketError(10038);
}

int connect(WinApplication* app, x86::CPU& cpu, SOCKET s,
            const sockaddr *name, int namelen)
{
    NFS2_USE(cpu);
    auto* socket = socketResource(app, s);
    if (!socket || !socket->isTcp()) return socketError(10038);
    if (!name || namelen < tcpAddressSize) return socketError(10014);
    if (name->sa_family != tcpFamily) return socketError(10047);
    x86::reg16 port;
    x86::reg32 address;
    std::memcpy(&port, name->sa_data, sizeof(port));
    std::memcpy(&address, name->sa_data + 2, sizeof(address));
    return socketResult(socket->tcpConnect(address, port));
}

SOCKET accept(WinApplication* app, x86::CPU& cpu, SOCKET s,
              sockaddr *addr, int* addrlen)
{
    NFS2_USE(cpu);
    auto* socket = socketResource(app, s);
    if (!socket || !socket->isTcp()) return SOCKET(socketError(10038));
    if (addr && (!addrlen || *addrlen < tcpAddressSize)) return SOCKET(socketError(10014));
    x86::reg16 port;
    int error;
    x86::reg32 ip;
    auto* accepted = socket->tcpAccept(ip, port, error);
    if (!accepted) return SOCKET(socketResult(error));
    if (addr) {
        writeTcpAddress(addr, ip, port);
        *addrlen = tcpAddressSize;
    }
    return app->allocateResource(accepted);
}

int __WSAFDIsSet(WinApplication* app, x86::CPU& cpu, SOCKET fd, fd_set* set)
{
    NFS2_USE(app);
    NFS2_USE(cpu);
    if (!set) return 0;
    for (unsigned i = 0; i < set->fd_count && i < FD_SETSIZE_WSA; ++i) {
        if (set->fd_array[i] == fd) return 1;
    }
    return 0;
}

static int transferTcp(WinApplication* app, x86::CPU& cpu, SOCKET s,
                       char* receive, const char* send, int len, int flags, bool reading)
{
    constexpr int msgPeek = 2;
    if ((flags && (!reading || flags != msgPeek)) || len < 0) return socketError(10022);
    if (len && !receive && !send) return socketError(10014);
    while (!cpu.terminate) {
        auto* socket = socketResource(app, s);
        if (!socket || !socket->isTcp()) return socketError(10038);
        const int result = socket->tcpTransfer(receive, send, len, reading, flags == msgPeek);
        if (result != -EAGAIN || socket->nonblocking) return socketResult(result);
        app->unlockContext(cpu);
        SDL_Delay(1);
        app->lockContext(cpu);
    }
    return socketError(10004);
}

int send(WinApplication* app, x86::CPU& cpu, SOCKET s, const char* buf, int len, int flags)
{
    return transferTcp(app, cpu, s, nullptr, buf, len, flags, false);
}

int recv(WinApplication* app, x86::CPU& cpu, SOCKET s, char* buf, int len, int flags)
{
    return transferTcp(app, cpu, s, buf, nullptr, len, flags, true);
}

int WSAGetLastError(WinApplication* app, x86::CPU& cpu)
{
    NFS2_USE(app);
    NFS2_USE(cpu);
    return lastSocketError;
}

}}
