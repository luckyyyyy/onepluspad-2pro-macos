# SPDX-License-Identifier: BSD-2-Clause-Patent
"""Single-purpose test response for the private lab LAN, without disk access."""

import socket
import sys
import time
from http.server import BaseHTTPRequestHandler, HTTPServer


class LabHTTP(HTTPServer):
    def server_bind(self):
        socket.socket.bind(self.socket, self.server_address)
        self.server_address = self.socket.getsockname()
        self.server_name, self.server_port = self.server_address


class Data(BaseHTTPRequestHandler):
    def do_GET(self):
        if self.path != "/erhai/4MiB":
            self.send_error(404)
            return
        self.send_response(200)
        self.send_header("Content-Length", "4194304")
        self.end_headers()
        start = time.monotonic()
        for _ in range(64):
            self.wfile.write(bytes(65536))
        print("4 MiB sent in", time.monotonic() - start, "s", flush=True)


s = LabHTTP((sys.argv[1], 0), Data)
print("port", s.server_port, flush=True)
s.timeout = 120
for _ in range(5):
    s.handle_request()
s.server_close()
