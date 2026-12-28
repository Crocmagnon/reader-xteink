#!/usr/bin/env python3
"""Forward HTTP to a server, holding each file download (/api/v1/files/) for a few seconds, so a scenario can
press Back during one. Prints the proxy's URL, then serves until killed.
  dev/slow_proxy.py <upstream-url> [delay-seconds, default 3]
  dev/slow_proxy.py <upstream-url> cut|norange
  dev/slow_proxy.py <upstream-url> sync [seconds, default 15]
With `sync`, the reply to POST /api/v1/sync is held instead, the server having taken the request (files are not
held), for the elapsed counter or a sync cut short.
With `cut`, nothing is held: a firmware download (/api/v1/firmware/<sha256>) without a Range header gets its
headers and half its body, then the connection closes; requests with a Range pass whole. `norange` cuts the
same way, then ignores the Range: 200 and the whole file, as a server without Range support. Both are logged on
stderr ("cut ...", "range ...").
"""
import re, sys, time, urllib.error, urllib.request
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

UPSTREAM = sys.argv[1].rstrip("/")
NORANGE = sys.argv[2:3] == ["norange"]
CUT = NORANGE or sys.argv[2:3] == ["cut"]
SYNC = sys.argv[2:3] == ["sync"]
DELAY = 0.0 if CUT or SYNC else float(sys.argv[2]) if len(sys.argv) > 2 else 3.0
SYNC_DELAY = float(sys.argv[3]) if SYNC and len(sys.argv) > 3 else 15.0
FIRMWARE = re.compile(r"/api/v1/firmware/[0-9a-f]{64}$")


class Proxy(BaseHTTPRequestHandler):
    def forward(self):
        body = self.rfile.read(int(self.headers.get("Content-Length") or 0)) or None
        forwarded = ("authorization", "content-type") if NORANGE else ("authorization", "content-type", "range")
        headers = {k: v for k, v in self.headers.items() if k.lower() in forwarded}
        req = urllib.request.Request(UPSTREAM + self.path, data=body, headers=headers, method=self.command)
        try:
            with urllib.request.urlopen(req) as r:
                status, data, rheaders = r.status, r.read(), r.headers
        except urllib.error.HTTPError as e:
            status, data, rheaders = e.code, e.read(), e.headers
        if self.path.startswith("/api/v1/files/"):
            time.sleep(DELAY)
        elif SYNC and self.path == "/api/v1/sync":
            time.sleep(SYNC_DELAY)
        cut = CUT and FIRMWARE.match(self.path) and status == 200 and "Range" not in self.headers
        if CUT and "Range" in self.headers:
            print(f"range {self.headers['Range']}: {status}", file=sys.stderr, flush=True)
        self.send_response(status)
        for name in ("Content-Type", "Content-Range", "ETag"):
            if rheaders.get(name):
                self.send_header(name, rheaders[name])
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        if cut:
            self.wfile.write(data[: len(data) // 2])
            self.close_connection = True
            print(f"cut {self.path} at {len(data) // 2} of {len(data)} bytes", file=sys.stderr, flush=True)
        else:
            self.wfile.write(data)

    do_GET = do_POST = forward


server = ThreadingHTTPServer(("127.0.0.1", 0), Proxy)
print(f"http://127.0.0.1:{server.server_port}", flush=True)
server.serve_forever()
