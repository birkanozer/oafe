#pragma once

namespace bridge
{
// True when an If-None-Match header value names `etag` (a quoted strong tag, e.g. "\"3bb47e555cf6d33a\""), so the
// phone page's static files can answer 304 Not Modified: a comma-separated list, each entry optionally weak (W/, the
// weak comparison RFC 9110 prescribes for If-None-Match), or "*". Null or empty header: false.
bool etagMatches(const char *ifNoneMatch /*nullable*/, const char *etag);
}  // namespace bridge
