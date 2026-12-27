"""Tests hx-bridge.exe --stdio without a Stomp: it must start a bridge by itself, answer like an MCP
server, share one bridge between sessions, and start a new one when the bridge dies. Also tests
--add-to-claude and --remove-from-claude against a stand-in for the claude command.

    python windows/tests/stdio_smoke.py build/windows/Release/hx-bridge.exe

Standard library only. Uses its own data folder and port, so a bridge in use is left alone (but a
plugged-in Stomp would be opened by the test bridge; it only gets calls that change nothing).
"""
import json
import os
import re
import subprocess
import sys
import tempfile
import time

EXE = os.path.abspath(sys.argv[1])
PORT = 18098


class Session:
    def __init__(self, data):
        self.p = subprocess.Popen([EXE, "--stdio", "--data", data, "--port", str(PORT)], stdin=subprocess.PIPE, stdout=subprocess.PIPE)
        self.id = 0

    def send(self, line):
        self.p.stdin.write(line.encode() + b"\n")
        self.p.stdin.flush()

    def call(self, method, params=None):
        self.id += 1
        self.send(json.dumps({"jsonrpc": "2.0", "id": self.id, "method": method, "params": params or {}}))
        r = json.loads(self.p.stdout.readline())
        assert r["id"] == self.id, r
        return r


def log(data):
    with open(os.path.join(data, "hx-bridge.log"), encoding="utf-8", errors="replace") as f:
        return f.read()


# Stands in for "claude mcp add|remove --scope user NAME [-- COMMAND ARGS...]".
FAKE_CLAUDE = """
import json, os, sys
path = os.path.join(os.environ["CLAUDE_CONFIG_DIR"], ".claude.json")
conf = json.load(open(path))
a = sys.argv[1:]
assert a[0] == "mcp" and a[2:4] == ["--scope", "user"], a
if a[1] == "add":
    assert a[4] not in conf["mcpServers"] and a[5] == "--", a
    conf["mcpServers"][a[4]] = {"type": "stdio", "command": a[6], "args": a[7:]}
else:
    del conf["mcpServers"][a[4]]
json.dump(conf, open(path, "w"))
"""


def test_claude_setup():
    d = tempfile.mkdtemp(prefix="hxbridge claude-")  # a space, as in "Program Files"
    conf = os.path.join(d, ".claude.json")
    xiao = {"hx-bridge": {"type": "http", "url": "http://hx-bridge.local/mcp"}}
    with open(conf, "w") as f:
        json.dump({"mcpServers": xiao}, f)
    with open(os.path.join(d, "fake.py"), "w") as f:
        f.write(FAKE_CLAUDE)
    with open(os.path.join(d, "claude.cmd"), "w") as f:
        f.write(f'@"{sys.executable}" "%~dp0fake.py" %*\n')
    env = dict(os.environ, CLAUDE_CONFIG_DIR=d, PATH=d + ";" + os.path.join(os.environ["SystemRoot"], "System32"))

    def run(option):
        r = subprocess.run([EXE, option, "--data", os.path.join(d, "data")], env=env, stdout=subprocess.PIPE, timeout=60)
        assert r.returncode == 0, (option, r)
        with open(conf) as f:
            return json.load(f)["mcpServers"]

    for _ in range(2):  # adding again replaces our entry and leaves the XIAO's alone
        servers = run("--add-to-claude")
        assert set(servers) == {"hx-bridge", "hx-bridge-pc"} and servers["hx-bridge"] == xiao["hx-bridge"], servers
        e = servers["hx-bridge-pc"]
        assert os.path.isfile(e["command"]) and e["args"][0] == "--stdio", e
    assert run("--remove-from-claude") == xiao


def main():
    test_claude_setup()
    data = tempfile.mkdtemp(prefix="hxbridge-")
    a, b = Session(data), Session(data)
    try:
        for s in (a, b):
            r = s.call("initialize", {"protocolVersion": "2025-06-18", "capabilities": {}, "clientInfo": {"name": "smoke", "version": "1"}})
            assert r["result"]["serverInfo"]["name"] == "hx-bridge", r
            s.send('{"jsonrpc":"2.0","method":"notifications/initialized"}')  # must get no answer
            assert len(s.call("tools/list")["result"]["tools"]) >= 20
        assert "content" in a.call("tools/call", {"name": "list_undo", "arguments": {}})["result"]
        a.send("{not json")
        assert json.loads(a.p.stdout.readline())["error"]["code"] == -32700
        text = log(data)
        assert text.count("HX Bridge for Windows") == 1, "two sessions must share one bridge\n" + text

        # The bridge dies: the next request starts another one.
        subprocess.run(["powershell", "-NoProfile", "-Command",
                        "Get-CimInstance Win32_Process -Filter \"name='hx-bridge.exe'\" | Where-Object { $_.CommandLine -like '*--background*"
                        + os.path.basename(data) + "*' } | ForEach-Object { Stop-Process -Id $_.ProcessId -Force }"], check=True)
        assert a.call("ping")["result"] == {}
        assert log(data).count("HX Bridge for Windows") == 2, log(data)

        for s in (a, b):
            s.p.stdin.close()
            assert s.p.wait(10) == 0
        for _ in range(40):  # nothing uses it any more: it quits by itself after about 20 s
            if re.search(r"quitting", log(data)):
                break
            time.sleep(1)
        else:
            raise AssertionError("the bridge did not quit\n" + log(data))
        print("ok")
    finally:
        for s in (a, b):
            s.p.kill()


main()
