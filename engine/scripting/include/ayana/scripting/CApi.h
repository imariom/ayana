#pragma once

// The engine's C ABI for gameplay code (D-054): the function table generated from the reflection manifest
// (<ayana/ayana_api.h>), filled with the engine's implementations. The C# runtime and C++ gameplay modules
// receive this table and an AyanaContext* (an api::Context, see Api.h).

#include <ayana/ayana_api.h>

#include "ayana/scripting/Api.h"

namespace ayana::scripting {

const AyanaApi* cApi();

inline AyanaContext* toC(api::Context& ctx) { return reinterpret_cast<AyanaContext*>(&ctx); }

} // namespace ayana::scripting
