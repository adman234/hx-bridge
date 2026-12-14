#!/usr/bin/env python3
"""A stand-in for the bridge, to try the app (or the page) without a Stomp.

    python android/tools/fake_bridge.py [port] [path/to/index_html.h]

Serves the page straight from the firmware source, answers its WebSocket with a made-up
preset, and prints what the page sends. Standard library only, no real device data.
"""
import base64, hashlib, json, pathlib, re, struct, sys
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

PORT = int(sys.argv[1]) if len(sys.argv) > 1 else 8080
ROOT = pathlib.Path(__file__).resolve().parents[2]
SOURCE = pathlib.Path(sys.argv[2]) if len(sys.argv) > 2 else ROOT / "firmware/bridge/src/index_html.h"
PAGE = "".join(re.findall(r'R"HTML\((.*?)\)HTML"', SOURCE.read_text("utf-8"), re.S)).encode()

STATUS = {"t": "status", "usb": True, "cfg": True, "editor": True, "notify": True, "up": 600}
NAMES = ["Test %d" % (i + 1) for i in range(128)]
PRESET = {"t": "preset", "have": True, "pos": 0, "name": NAMES[0], "snap": 0, "tempo": 120,
          "snaps": ["Verse", "Chorus", "Solo", "Snapshot 4"],
          "blocks": [{"s": s, "m": 1, "on": s % 2 == 1, "b": False, "np": 2, "v": [0.5, 0.25]} for s in (1, 2, 3, 5)],
          "io": [], "sc": {"on": [42, 42, 42, 42], "c": []}}
API = {"/api/irs": {"irs": []}, "/api/undo": [], "/api/globals": []}


def frame(text):
    data = text.encode()
    head = bytes([0x81]) + (bytes([len(data)]) if len(data) < 126 else b"\x7e" + struct.pack(">H", len(data)))
    return head + data


class Bridge(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, *args):
        pass

    def say(self, text):
        print(text, flush=True)

    def reply(self, code, kind, body):
        self.send_response(code)
        self.send_header("Content-Type", kind)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self):
        path = self.path.split("?")[0]
        if path == "/ws":
            return self.socket()
        self.say("GET " + self.path)
        if path == "/":
            self.reply(200, "text/html", PAGE)
        elif path == "/log":
            self.reply(200, "text/plain", b"fake bridge log\n")
        elif path in API:
            self.reply(200, "application/json", json.dumps(API[path]).encode())
        else:
            self.reply(404, "text/plain", b"not found")

    def do_POST(self):
        size = len(self.rfile.read(int(self.headers.get("Content-Length", 0))))
        self.say("POST %s (%d bytes)" % (self.path, size))
        self.reply(200, "text/plain", b"OK")

    def socket(self):
        key = self.headers["Sec-WebSocket-Key"] + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"
        self.send_response(101)
        self.send_header("Upgrade", "websocket")
        self.send_header("Connection", "Upgrade")
        self.send_header("Sec-WebSocket-Accept", base64.b64encode(hashlib.sha1(key.encode()).digest()).decode())
        self.end_headers()
        self.close_connection = True
        who = "ws %d" % self.client_address[1]
        self.say(who + " open")
        for m in (STATUS, {"t": "presets", "names": NAMES}, PRESET):
            self.wfile.write(frame(json.dumps(m)))
        try:
            while True:
                first, second = self.rfile.read(2)
                size = second & 127
                if size == 126:
                    size = struct.unpack(">H", self.rfile.read(2))[0]
                mask = self.rfile.read(4)
                data = bytes(b ^ mask[i % 4] for i, b in enumerate(self.rfile.read(size)))
                if first & 15 == 8:
                    break
                if first & 15 == 1:
                    self.say(who + " sent " + data.decode())
        except (ValueError, OSError):
            pass
        self.say(who + " closed")


print("http://0.0.0.0:%d/ with %s" % (PORT, SOURCE), flush=True)
ThreadingHTTPServer(("0.0.0.0", PORT), Bridge).serve_forever()
