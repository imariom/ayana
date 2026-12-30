#include "Transport.h"

// AYANA_NETWORK is off.

namespace ayana::net {

bool available() { return false; }
void simulate(const Conditions&) {}
std::string addressHere() { return {}; }

std::unique_ptr<Transport> makeTransport(std::string& error) {
    error = "This build has no multiplayer";
    return nullptr;
}

} // namespace ayana::net
