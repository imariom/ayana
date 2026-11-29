#pragma once

// Native debugger detection (M3 step 15, D-064): "Wait for debugger" and Attach Debugger.

#include "ayana/core/Types.h"

namespace ayana {

// True while a native debugger (lldb, gdb, Visual Studio) is attached to this process. A managed-only (coreclr)
// debugger doesn't count: C# asks Debugger.IsAttached through its runtime (BehaviourRuntime::debuggerAttached).
bool nativeDebuggerAttached();

// This process's id.
u32 currentProcessId();

} // namespace ayana
