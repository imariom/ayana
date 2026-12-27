#!/usr/bin/env python3
"""Runs ayana_http_tests against a local server that answers like the AI providers' APIs (M3-B1, D-197).

Plain HTTP on 127.0.0.1: TLS is the OS's (or libcurl's) job, and the tests are about streaming, headers, errors and
cancelling. Usage: test_http.py <ayana_http_tests> [doctest options]
"""

import json
import os
import socket
import subprocess
import sys
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

FIXTURES = os.path.join(os.path.dirname(os.path.abspath(__file__)), "fixtures")

# Split on purpose: a field across two chunks, a CR LF across two chunks.
SSE_CHUNKS = [
    ": ping\n\n",
    "event: message_start\nda",
    'ta: {"a":1}\r',
    "\n\r\n",
    "data: line one\ndata: line two\n\n",
    "event: done\ndata: [DONE]\n\n",
]


collected = []  # what /collect was sent: [content type, body]


class Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, *args):  # quiet
        pass

    def body(self):
        n = int(self.headers.get("Content-Length") or 0)
        return self.rfile.read(n).decode("utf-8") if n else ""

    def reply(self, status, payload, headers=()):
        data = payload.encode("utf-8")
        self.send_response(status)
        self.send_header("Content-Length", str(len(data)))
        for k, v in headers:
            self.send_header(k, v)
        self.end_headers()
        self.wfile.write(data)

    def start_chunked(self, content_type):
        self.send_response(200)
        self.send_header("Content-Type", content_type)
        self.send_header("Transfer-Encoding", "chunked")
        self.send_header("Cache-Control", "no-cache")
        self.end_headers()

    def chunk(self, text):
        data = text.encode("utf-8")
        self.wfile.write(b"%x\r\n%s\r\n" % (len(data), data))
        self.wfile.flush()

    def route(self):
        if self.path == "/echo":
            body = self.body()
            headers = {k.lower(): v for k, v in self.headers.items()}
            self.reply(200, json.dumps({"method": self.command, "headers": headers, "body": body}),
                       [("Content-Type", "application/json")])
        elif self.path.startswith("/collect/"):  # analytics (D-383): .../200 takes it, others don't
            collected.append([self.headers.get("Content-Type"), json.loads(self.body())])
            self.reply(int(self.path.rsplit("/", 1)[1]), "{}")
        elif self.path == "/collected":
            self.reply(200, json.dumps(collected))
            collected.clear()
        elif self.path == "/sse":
            self.body()
            self.start_chunked("text/event-stream")
            for c in SSE_CHUNKS:
                self.chunk(c)
                time.sleep(0.02)
            self.wfile.write(b"0\r\n\r\n")
        elif self.path == "/status/429":
            self.body()
            self.reply(429, json.dumps({"error": {"type": "rate_limit_error", "message": "Slow down"}}),
                       [("Content-Type", "application/json"), ("Retry-After", "7")])
        elif self.path == "/hang":
            self.body()
            self.start_chunked("text/event-stream")
            self.chunk(": ping\n\n")
            time.sleep(30)  # the client cancels, or times out
            self.close_connection = True
        elif self.path == "/cut":
            self.body()
            self.send_response(200)
            self.send_header("Content-Length", "100")
            self.end_headers()
            self.wfile.write(b"0123456789")
            self.wfile.flush()
            self.connection.shutdown(socket.SHUT_RDWR)
            self.close_connection = True
        elif self.path == "/v1/responses":
            # Like OpenAI's Responses API: the key, then a recorded stream in small chunks.
            body = json.loads(self.body() or "{}")
            if self.headers.get("Authorization") != "Bearer test-key":
                self.reply(401, json.dumps({"error": {"message": "Incorrect API key provided", "type": "invalid_request_error",
                                                      "param": None, "code": "invalid_api_key"}}),
                           [("Content-Type", "application/json")])
                return
            if body.get("stream") is not True or body.get("store") is not False:
                self.reply(400, json.dumps({"error": {"message": "expected stream and store false"}}))
                return
            self.start_chunked("text/event-stream")
            with open(os.path.join(FIXTURES, "openai", "tool_call.sse"), encoding="utf-8") as f:
                stream = f.read()
            for i in range(0, len(stream), 97):
                self.chunk(stream[i:i + 97])
            self.wfile.write(b"0\r\n\r\n")
        elif self.path == "/v1/messages":
            # Like Anthropic's Messages API: the key and version, then a recorded stream in small chunks.
            body = json.loads(self.body() or "{}")
            if self.headers.get("x-api-key") != "test-key":
                self.reply(401, json.dumps({"type": "error", "error": {"type": "authentication_error",
                                                                       "message": "invalid x-api-key"}}),
                           [("Content-Type", "application/json")])
                return
            if self.headers.get("anthropic-version") != "2026-10-21" or body.get("stream") is not True or \
                    body.get("tool_choice") != {"type": "auto"}:
                self.reply(400, json.dumps({"type": "error", "error": {"type": "invalid_request_error",
                                                                       "message": "unexpected request"}}))
                return
            self.start_chunked("text/event-stream")
            with open(os.path.join(FIXTURES, "anthropic", "tool_call.sse"), encoding="utf-8") as f:
                stream = f.read()
            for i in range(0, len(stream), 97):
                self.chunk(stream[i:i + 97])
            self.wfile.write(b"0\r\n\r\n")
        else:
            self.reply(404, "not found")

    def do_GET(self):
        try:
            self.route()
        except (BrokenPipeError, ConnectionResetError):
            pass

    do_POST = do_GET


class Server(ThreadingHTTPServer):
    daemon_threads = True

    def handle_error(self, request, client_address):
        """Says nothing. Tests hang up on purpose, and a thread still printing about it when Python exits aborts the
        whole run ("could not acquire lock for stderr"), as happened on Windows. The tests check the client's side."""


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        return 2
    server = Server(("127.0.0.1", 0), Handler)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    env = dict(os.environ, AYANA_HTTP_TEST_URL="http://127.0.0.1:%d" % server.server_address[1])
    try:
        return subprocess.run(sys.argv[1:], env=env).returncode
    finally:
        server.shutdown()


if __name__ == "__main__":
    sys.exit(main())
