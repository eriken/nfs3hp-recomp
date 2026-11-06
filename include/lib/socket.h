#ifndef LIB_SOCKET_H_
#define LIB_SOCKET_H_

#include <lib/winapp.h>
#include <deque>

namespace win32
{

class Socket : public GenericResource
{
public:
    explicit Socket(unsigned player);
    ~Socket();

    static Socket* openTcp(int& error);
    bool isTcp() const { return m_fd >= 0; }
    int tcpBind(x86::reg16 port);
    int tcpName(x86::reg32& ip, x86::reg16& port);
    int tcpConnect(x86::reg32 address, x86::reg16 port);
    int tcpListen(int backlog);
    Socket* tcpAccept(x86::reg32& ip, x86::reg16& port, int& error);
    int tcpShutdown(int how);
    int tcpTransfer(char* receive, const char* send, int size, bool reading, bool peek);
    int tcpOption(int level, int name, int value);
    bool tcpReady(unsigned kind) const;

    int bind(x86::reg16 port);
    int sendTo(const char* data, int size, x86::reg64 node, x86::reg16 port);
    int receiveFrom(char* data, int size, x86::reg64& node, x86::reg16& port);
    bool readable();
    bool nonblocking = false;
    bool isBound() const { return m_port != 0; }
    static x86::reg64 playerNode(unsigned player);
    x86::reg32 getAddress() const { return m_address; }
    x86::reg64 getNode() const { return m_node; }
    x86::reg16 getPort() const { return m_port; }

    static void init();
    static void fini();
    static x86::reg32 parseIPv4(const char* address);
    static x86::reg32 netToA(WinApplication* app, x86::reg32 address);

private:
    enum class Transport { Tcp };
    Socket(int fd, Transport);
    int m_fd = -1;
    int pollIncoming();

    struct Packet {
        x86::reg64 node;
        x86::reg16 port;
        std::vector<char> payload;
    };
    std::deque<Packet> m_incoming;
    unsigned m_player;
    x86::reg32 m_address = 0;
    x86::reg64 m_node;
    x86::reg16 m_port = 0;
};

}

#endif
