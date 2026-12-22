#pragma once

#include <cstddef>
#include <cstdint>

#include "IrisConfig.hpp"
#include "core/Cert.hpp"

// The HTTPS sessions, by socket (plans/m32-https/design.md "Connections"): mbedTLS straight on the lwIP sockets, one
// configuration and one certificate for all of them, TLS 1.2, ECDHE-ECDSA with AES-128-GCM, session tickets. The front
// door (net/FrontDoor) opens them and runs their handshakes; from its hand-over on, net/Ws gives send, recv and pending
// to esp_http_server, and everything else that writes to such a socket (live view, pushes, a FIN) goes through here: a
// raw send() or shutdown() on it would break the stream.
// Threads: a session is used by one task at a time (the front door, then the httpd task, or the task that holds its
// async request). Handshakes run in the front door's task only: the ticket and key contexts have no lock.
namespace iris::tls
{
// Front door's task, once, with the radio on (the ticket keys come from its noise): false when the pair does not parse or memory ran out.
bool begin(const cert::Pair &pair);

enum class Step : uint8_t
{
    Read,   // waiting for the client
    Write,  // waiting for room to send
    Ready,  // the handshake is done
    Failed
};
bool open(int fd);  // a session on a fresh socket; false: no memory (the socket stays the caller's)
Step step(int fd);  // goes on with the handshake, never waiting for the socket; sleeps a tick between its parts
bool heard(int fd);  // the client has sent something
int progress(int fd);  // how far the handshake is: 0 until the ClientHello is taken, then it grows with every step

bool has(int fd);  // fd is an open HTTPS session
// As esp_http_server's send and recv functions: bytes done, 0 (recv: the client closed), HTTPD_SOCK_ERR_TIMEOUT (nothing
// moved for cfg::kHttpStallMs, or for the session's send timeout; or `totalMs` are over: the bytes of a record that is
// not whole yet are kept; send the same bytes again or close the session) or HTTPD_SOCK_ERR_FAIL. No call outlasts its
// time by more than a moment, whatever the client sends (core/IoLimit).
int send(int fd, const char *buf, size_t n, uint32_t totalMs = cfg::kHttpSendMs);  // one record, 4 KB at most
int recv(int fd, char *buf, size_t n, uint32_t totalMs);
size_t pending(int fd);  // bytes decrypted and not yet read (select() does not see them)
uint32_t setSendTimeout(int fd, uint32_t ms);  // the old one; cfg::kHttpStallMs at first

// All of buf by `deadline` (millis()): false when it did not go out (the stream is then cut: end the session).
bool sendBy(int fd, const void *buf, size_t n, uint32_t deadline);
// A whole message of at most one record (4 KB) for a client that may not be reading: n when it was taken (what the
// socket had no room for within `ms` goes out before the session's next send), HTTPD_SOCK_ERR_TIMEOUT when an earlier
// one still waits (nothing of this one was taken), HTTPD_SOCK_ERR_FAIL.
int push(int fd, const char *buf, size_t n, uint32_t ms);
bool gone(int fd);  // the client closed (looks without waiting; drops what it sent)

// Closes the session's sending side, without waiting: the TLS close message, then a FIN. `both`: the reading side too,
// so the server reads the end of the stream and closes the session itself.
void end(int fd, bool both = true);
bool stalled(int fd);  // a send() timed out and was not finished: nothing else may be sent on it
void close(int fd);    // the session's memory and its socket; any other fd: only the socket
}  // namespace iris::tls
