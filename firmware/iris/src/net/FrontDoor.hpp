#pragma once

#include <esp_http_server.h>

// The task that owns ports 443 and 80 (plans/m32-https/design.md "Connections", H5). It accepts, runs up to
// cfg::kHandshakes TLS handshakes side by side, each within core/FrontDoor's limits, and hands a finished session
// (net/Tls) to the httpd task: a client that stays silent, or a 0.5 s handshake, never holds a request on an open
// connection. esp_http_server's own listener is closed, so it serves no socket that did not come through here. Port 80
// answers one redirect to https:// (core/FrontDoor redirect) and serves nothing.
// Without a usable certificate (net/Cert could not even make one for this boot) port 443 stays closed and port 80 says
// so in plain text; TCP :4030 and the USB console are not touched by it.
namespace iris::door
{
// After httpd_start() and the handlers: closes `server`'s listener and starts the task. False: not started.
bool begin(httpd_handle_t server);

// The rest of what needs esp_http_server's internals (FrontDoor.cpp says which).
// Server task: the socket of the request being read, matched or answered, -1 outside one. Never remembered from a read:
// a pipelined request comes whole from the server's own buffer.
int requestFd();
// Server task: changes with every request a session finishes, so (fd, this) names the request being read.
uint64_t requestCount();
// Server task, first thing in the WebSocket handler: the session ends by the handler's ESP_FAIL alone. The server also
// queues a close by session place when a WebSocket ends (close frame, end of stream, broken frame); run after the place
// was given away, that would free the next session, maybe under a task that is sending on it.
void endOnce(int fd);
// Any task: httpd_req_async_handler_complete without its endless wait for a place in the server's queue (an upload
// holds the server for up to 2 minutes).
void giveBack(httpd_req_t *req);
}  // namespace iris::door
