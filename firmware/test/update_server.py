#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
"""Plays GitHub for the update of a board with the debug build.

The PC connects to the board (command "update tunnel", port 8081) and answers its HTTP requests over
this connection, so no port of the PC has to be open. As a module: Server(host, folder).start().
update_server.py HOST FOLDER   folder with stable.json and v1/... , made by tools/release.py
"""
import http.server
import pathlib
import re
import socket
import sys
import threading
import time


class Server(threading.Thread):
    def __init__(self, host, folder, log=print):
        super().__init__(daemon=True)
        self.host, self.folder, self.log = host, pathlib.Path(folder), log
        self.break_after = None  # bytes of a file, then the connection is closed, once
        self.damage = False      # one wrong byte in the next file
        self.replace = {}        # path: other content
        self.running = True
        self.sent = 0

    def run(self):
        outer = self

        class Handler(http.server.BaseHTTPRequestHandler):
            protocol_version = "HTTP/1.1"

            def log_message(self, *a):
                pass

            def do_GET(self):
                name = self.path.lstrip("/")
                file = (outer.folder / name).resolve()
                if name in outer.replace:
                    data = outer.replace[name]
                elif outer.folder.resolve() in file.parents and file.is_file():
                    data = file.read_bytes()
                else:
                    outer.log(f"  404 {name}")
                    self.send_error(404)
                    return
                start = 0
                if m := re.fullmatch(r"bytes=(\d+)-", self.headers.get("Range", "")):
                    start = int(m[1])
                outer.log(f"  GET {name} from {start} of {len(data)}")
                self.send_response(206 if start else 200)
                self.send_header("Content-Length", str(len(data) - start))
                self.end_headers()
                data = data[start:]
                if outer.damage and len(data) > 100000:
                    outer.damage = False
                    data = data[:50000] + bytes([data[50000] ^ 1]) + data[50001:]
                    outer.log("  one byte damaged")
                if outer.break_after and len(data) > outer.break_after:
                    data, outer.break_after = data[:outer.break_after], None
                    self.close_connection = True
                    outer.log(f"  connection cut after {len(data)}")
                self.wfile.write(data)
                outer.sent += len(data)

        while self.running:
            try:
                with socket.create_connection((self.host, 8081), timeout=3) as s:
                    s.settimeout(30)
                    Handler(s, (self.host, 8081), None)
            except OSError:
                pass
            time.sleep(0.05)


if __name__ == "__main__":
    Server(sys.argv[1], sys.argv[2]).start()
    while True:
        time.sleep(1)
