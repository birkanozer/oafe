#include "net/Tcp4030.hpp"

#include <lwip/sockets.h>

#include <cerrno>

#include "BridgeConfig.hpp"
#include "core/Lx200Framer.hpp"
#include "net/Prime.hpp"

namespace bridge::tcp4030
{
namespace
{
constexpr ClientId kFirstId = 1 + cfg::kMaxWsClients;

struct Client
{
    int fd       = -1;
    bool dead    = false;  // a reply could not be sent: closed on the next poll (never from inside an arbiter callback)
    bool started = false;  // its first byte has passed lx200StreamStartOk
    Lx200Framer framer;
};

int listenFd = -1;
Client clients[cfg::kMaxTcpClients];

Client *slot(ClientId c)
{
    return owns(c) ? &clients[c - kFirstId] : nullptr;
}

void setOpt(int fd, int level, int name, int value)
{
    setsockopt(fd, level, name, &value, sizeof(value));  // best effort: a failure only loses latency or dead-peer detection
}

void close(Client &cl, ClientId id, Arbiter &arbiter)
{
    ::close(cl.fd);
    cl.fd   = -1;
    cl.dead = false;
    arbiter.disconnect(id);
}

void accept(Arbiter &arbiter)
{
    for (;;)
    {
        const int fd = ::accept(listenFd, nullptr, nullptr);
        if (fd < 0)
            return;
        Client *spare = nullptr;
        for (Client &cl : clients)
            if (cl.fd < 0 && !spare)
                spare = &cl;
        if (!spare)
        {
            ::close(fd);  // over the limit: closed at once
            continue;
        }
        fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
        setOpt(fd, IPPROTO_TCP, TCP_NODELAY, 1);
        setOpt(fd, SOL_SOCKET, SO_KEEPALIVE, 1);
        setOpt(fd, IPPROTO_TCP, TCP_KEEPIDLE, cfg::kKeepIdleS);
        setOpt(fd, IPPROTO_TCP, TCP_KEEPINTVL, cfg::kKeepIntervalS);
        setOpt(fd, IPPROTO_TCP, TCP_KEEPCNT, cfg::kKeepCount);
        spare->fd     = fd;
        spare->dead    = false;
        spare->started = false;
        spare->framer  = Lx200Framer{};
        arbiter.disconnect(static_cast<ClientId>(kFirstId + (spare - clients)));  // a fresh start for the id
    }
}
}  // namespace

bool owns(ClientId c)
{
    return c >= kFirstId && c < kFirstId + cfg::kMaxTcpClients;
}

bool begin()
{
    listenFd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (listenFd < 0)
        return false;
    setOpt(listenFd, SOL_SOCKET, SO_REUSEADDR, 1);
    sockaddr_in addr{};
    addr.sin_family      = AF_INET;
    addr.sin_port        = htons(cfg::kLx200TcpPort);
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(listenFd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) != 0 || listen(listenFd, cfg::kMaxTcpClients) != 0 ||
        fcntl(listenFd, F_SETFL, fcntl(listenFd, F_GETFL, 0) | O_NONBLOCK) != 0)
    {
        ::close(listenFd);
        listenFd = -1;
        return false;
    }
    return true;
}

void poll(Arbiter &arbiter)
{
    if (listenFd < 0)
        return;
    for (uint8_t i = 0; i < cfg::kMaxTcpClients; ++i)
        if (clients[i].fd >= 0 && clients[i].dead)
            close(clients[i], static_cast<ClientId>(kFirstId + i), arbiter);
    accept(arbiter);
    for (uint8_t i = 0; i < cfg::kMaxTcpClients; ++i)
    {
        Client &cl        = clients[i];
        const ClientId id = static_cast<ClientId>(kFirstId + i);
        if (cl.fd < 0)
            continue;
        uint8_t buf[128];
        const int n = recv(cl.fd, buf, sizeof(buf), MSG_DONTWAIT);
        if (n == 0 || (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK))
        {
            close(cl, id, arbiter);  // peer closed, reset, or keepalive gave up
            continue;
        }
        if (n < 0)
            continue;
        if (!cl.started && !lx200StreamStartOk(buf[0]))
        {
            close(cl, id, arbiter);  // not LX200 (e.g. a web page's fetch() to :4030): nothing of it reaches the Robin
            continue;
        }
        cl.started   = true;
        const int fd = cl.fd;
        // A kick inside submit() closes the client mid-chunk: every command re-checks it is still the same live client.
        cl.framer.feed(
            buf, static_cast<size_t>(n),
            [&](const char *cmd, size_t len) {
                if (cl.fd == fd && !cl.dead)
                {
                    prime::stellarium(cmd, len);  // a move or Sync: the prime page shows it with Stop (design P9)
                    arbiter.submit(id, cmd, len);
                }
            },
            [] {});  // over-long command: dropped (a local '0' would overtake replies still queued in the arbiter)
    }
}

bool reply(ClientId c, const char *p, size_t n)
{
    Client *cl = slot(c);
    if (!cl || cl->fd < 0 || cl->dead)
        return true;
    if (send(cl->fd, p, n, MSG_DONTWAIT) == static_cast<int>(n))
        return true;
    cl->dead = true;  // not reading or gone; a partial reply would desync it anyway. Closed on the next poll.
    return false;
}

void kick(ClientId c)
{
    Client *cl = slot(c);
    if (!cl || cl->fd < 0)
        return;
    ::close(cl->fd);  // the arbiter has already dropped its state
    cl->fd   = -1;
    cl->dead = false;
}
}  // namespace bridge::tcp4030
