#pragma once

namespace mk {

// Temporary, until the real server in phase 5: accepts one client and sends
// each of its frames straight back until it disconnects. A client that breaks
// the protocol is dropped without an exception.
void echoOneClient(int listenFd);

}  // namespace mk
