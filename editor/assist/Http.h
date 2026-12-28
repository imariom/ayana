#pragma once

// The engine's HTTP client (engine/http), under Assist's names.
#include <ayana/http/Http.h>

namespace ayana::editor::assist {
using http::base64;
using http::findHeader;
using http::HttpEvent;
using http::HttpHeaders;
using http::HttpRequest;
using http::HttpStream;
} // namespace ayana::editor::assist
