#!/usr/bin/env python3
"""Tests for backup.py and install.py against a fake clock on localhost. Run: python3 tools/test_tools.py"""
from pathlib import Path
import contextlib, hashlib, io, itertools, json, os, struct, sys, tempfile, threading, unittest, zlib
from http.server import BaseHTTPRequestHandler, HTTPServer
from contextlib import redirect_stdout
from unittest import mock
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import backup, install, set_wifi


def make_img(project=b"deskclock", version=b"0.1", n=100, sha=b"\x11\x22\x33\x44" + b"\0" * 28):
    """Minimal ESP32-C2 image: 24-byte header, 8-byte segment header, then esp_app_desc_t at 0x20."""
    img = bytearray(max(n, 32 + 256))
    img[0], img[1] = 0xE9, 1
    img[12:14] = struct.pack("<H", 12)
    img[32:36] = struct.pack("<I", 0xABCD5432)
    img[48:48 + len(version)] = version
    img[80:80 + len(project)] = project
    img[176:208] = sha
    return img


def make_flash():
    f = bytearray(b"\xff" * backup.FLASH_SIZE)
    t = b"".join(b"\xaa\x50" + struct.pack("<BBII16sI", ty, sub, off, size, n.encode(), 0) for n, ty, sub, off, size in backup.LAYOUT)
    t += b"\xeb\xeb" + b"\xff" * 14 + hashlib.md5(t).digest()
    f[0x8000:0x8000 + len(t)] = t
    f[0x10000:0x10018] = bytes([0xE9, 5, 2, 0x2F]) + b"\0" * 8 + struct.pack("<H", 12) + b"\0" * 10
    p = bytearray(b"\xff" * 4096)
    p[0:4] = struct.pack("<I", 0xFFFFFFFE); p[4:8] = struct.pack("<I", 1); p[8] = 0xFE
    p[28:32] = struct.pack("<I", zlib.crc32(bytes(p[4:28]), 0xFFFFFFFF))
    p[64:76] = b"nvs.net80211"
    f[0x9000:0xA000] = p
    return bytes(f)


FLASH = make_flash()
state = {"fail_once": True, "reverted": False, "project": "deskclock-backup", "version": "SDC2 V1.2.0", "uploaded": False, "upload": (200, b"OK"), "safety": None, "flash_hits": 0, "set": {}, "token": "goodtoken"}


class Fake(BaseHTTPRequestHandler):
    def log_message(self, *a): pass
    def send(self, code, body, ct="application/json"):
        self.send_response(code); self.send_header("Content-Length", str(len(body))); self.send_header("Content-Type", ct); self.end_headers()
        self.wfile.write(body)
    def do_GET(self):
        if self.path == "/safety/status" and state["safety"]:
            return self.send(200, json.dumps(state["safety"]).encode())
        if self.path == "/status":
            return self.send(200, json.dumps({"project": state["project"], "version": "0.1", "timer_ms_left": 500000}).encode())
        if self.path == "/version":
            if state["version"] is None: return self.send(404, b"")
            return self.send(200, state["version"].encode(), "text/plain")
        if self.path.startswith("/api/set"):
            q = dict(kv.split("=", 1) for kv in self.path.split("?")[1].split("&"))
            state["set"][q["key"]] = q["value"]
            return self.send(200, b"{}")
        if self.path.startswith("/flash"):
            state["flash_hits"] += 1
            q = dict(kv.split("=") for kv in self.path.split("?")[1].split("&"))
            off = int(q["off"])
            if off == 0x20000 and state["fail_once"]:
                state["fail_once"] = False
                return self.send(500, b"x")
            return self.send(200, FLASH[off:off + int(q["len"])], "application/octet-stream")
        self.send(404, b"")
    def do_POST(self):
        if self.path == "/revert":
            state["reverted"] = True
            return self.send(200, b"{}")
        if self.path == "/safety/revert":
            if self.headers.get("X-Clock-Token") != state["token"]:
                return self.send(401, b"unauthorized")
            state["reverted"] = True
            state["version"] = "SDC2 V1.2.0"
            return self.send(200, b'{"reverting":true}')
        if self.path == "/update_ota":
            self.rfile.read(int(self.headers["Content-Length"]))
            state["uploaded"] = True
            return self.send(*state["upload"])
        self.send(404, b"")


class T(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.srv = HTTPServer(("127.0.0.1", 0), Fake)
        backup.PORT = install.PORT = set_wifi.PORT = cls.srv.server_port
        threading.Thread(target=cls.srv.serve_forever, daemon=True).start()

    @classmethod
    def tearDownClass(cls):
        cls.srv.shutdown()
        cls.srv.server_close()

    def test_check_good_and_bad(self):
        self.assertEqual(backup.check(FLASH)[0], [])
        bad = bytearray(FLASH); bad[0x10000] = 0
        self.assertTrue(backup.check(bytes(bad))[0])
        bad = bytearray(FLASH); bad[0x10000 + 12] = 5
        self.assertTrue(backup.check(bytes(bad))[0])
        bad = bytearray(FLASH); bad[0x9000 + 8] = 0xFF
        self.assertTrue(backup.check(bytes(bad))[0])
        bad = bytearray(FLASH); bad[0x8000 + 6] ^= 1
        self.assertTrue(backup.check(bytes(bad))[0])
        self.assertTrue(backup.check(FLASH[:-1])[0])

    def test_download_retries_and_saves(self):
        state.update(fail_once=True, reverted=False)
        with tempfile.TemporaryDirectory() as d:
            sys.argv = ["backup.py", "--ip", "127.0.0.1", "--out", d]
            with redirect_stdout(io.StringIO()):
                with self.assertRaises(SystemExit) as e:
                    backup.main()
            self.assertEqual(e.exception.code, 0)
            names = sorted(os.listdir(d))
            self.assertEqual(len(names), 2)
            data = Path(d, names[0]).read_bytes()
            self.assertEqual(data, FLASH)
            self.assertIn(hashlib.sha256(data).hexdigest(), Path(d, names[1]).read_text())
            self.assertEqual(os.stat(os.path.join(d, names[0])).st_mode & 0o077, 0)
            self.assertTrue(state["reverted"])

    def test_refuses_wrong_firmware(self):
        state["project"] = "something-else"
        try:
            with self.assertRaises(SystemExit):
                backup.download("127.0.0.1", 1)
        finally:
            state["project"] = "deskclock-backup"

    def test_refuses_public_ip(self):
        sys.argv = ["backup.py", "--ip", "8.8.8.8"]
        with self.assertRaises(SystemExit):
            backup.main()

    def test_install_refusals(self):
        img = make_img()
        with tempfile.TemporaryDirectory() as d:
            good = os.path.join(d, "SDC2_x.bin"); Path(good).write_bytes(img)
            wrongname = os.path.join(d, "x.bin"); Path(wrongname).write_bytes(img)
            img[12] = 9
            wrongchip = os.path.join(d, "SDC2_y.bin"); Path(wrongchip).write_bytes(img)
            nodesc = make_img(); nodesc[32:36] = b"\0\0\0\0"
            nodescp = os.path.join(d, "SDC2_z.bin"); Path(nodescp).write_bytes(nodesc)
            big = make_img(n=install.MAX_SIZE + 1)
            bigp = os.path.join(d, "SDC2_big.bin"); Path(bigp).write_bytes(big)
            Path(os.path.join(d, "SDC2_max.bin")).write_bytes(make_img(n=install.MAX_SIZE))
            for path in (wrongname, wrongchip, nodescp, bigp):
                sys.argv = ["install.py", "--ip", "127.0.0.1", "--yes", path]
                state["uploaded"] = False
                with redirect_stdout(io.StringIO()), self.assertRaises(SystemExit) as e:
                    install.main()
                self.assertEqual(e.exception.code, 1)
                self.assertFalse(state["uploaded"])
            self.assertEqual(install.check_image(bytes(make_img(n=install.MAX_SIZE)), "SDC2_max.bin")[0], "deskclock")
            state["version"] = "SDC2 V1.1.0"   # not the supported clock: refused before any upload
            sys.argv = ["install.py", "--ip", "127.0.0.1", "--yes", good]
            try:
                with redirect_stdout(io.StringIO()), self.assertRaises(SystemExit):
                    install.main()
            finally:
                state["version"] = "SDC2 V1.2.0"
            self.assertFalse(state["uploaded"])

    def run_install(self, path):
        sys.argv = ["install.py", "--ip", "127.0.0.1", "--yes", path]
        out = io.StringIO()
        with redirect_stdout(out), contextlib.redirect_stderr(out), mock.patch("time.sleep", lambda s: None), mock.patch("time.time", side_effect=itertools.count(0, 40)):
            try:
                install.main()
                code = 0
            except SystemExit as e:
                code = e.code
        return code, out.getvalue()

    def test_install_upload_status_and_identity(self):
        with tempfile.TemporaryDirectory() as d:
            main_img = os.path.join(d, "SDC2_deskclock_v0.7.bin")
            Path(main_img).write_bytes(make_img())
            bk = os.path.join(d, "SDC2_deskclock_backup_v0.2.bin")
            Path(bk).write_bytes(make_img(project=b"deskclock_backup"))
            try:
                state.update(upload=(500, b"Error"))
                code, out = self.run_install(main_img)
                self.assertEqual(code, 1); self.assertIn("did not accept", out)
                state.update(upload=(200, b"FAIL"))
                self.assertEqual(self.run_install(main_img)[0], 1)
                # accepted, but the clock still answers as something else: uncertain, not Done
                state.update(upload=(200, b"OK"), safety={"ver": "0.6", "sha": "deadbeef"})
                code, out = self.run_install(main_img)
                self.assertEqual(code, 3); self.assertIn("uncertain", out); self.assertNotIn("Done", out)
                # main image identified by the ELF sha prefix
                state.update(safety={"ver": "0.7", "sha": "11223344"})
                code, out = self.run_install(main_img)
                self.assertEqual(code, 0); self.assertIn("Done", out)
                # backup image: project must be deskclock-backup
                state.update(project="deskclock-backup", safety=None)
                code, out = self.run_install(bk)
                self.assertEqual(code, 0); self.assertIn("Done", out)
                state.update(project="stock")
                code, out = self.run_install(bk)
                self.assertEqual(code, 3); self.assertIn("did not identify itself", out)
            finally:
                state.update(upload=(200, b"OK"), safety=None, project="deskclock-backup")

    def test_backup_out_dir(self):
        with tempfile.TemporaryDirectory() as d:
            new = os.path.join(d, "a", "b")
            sys.argv = ["backup.py", "--ip", "127.0.0.1", "--out", new, "--no-revert"]
            state.update(fail_once=False)
            with redirect_stdout(io.StringIO()), self.assertRaises(SystemExit) as e:
                backup.main()
            self.assertEqual(e.exception.code, 0)
            self.assertEqual(len(os.listdir(new)), 2)
            self.assertFalse([n for n in os.listdir(new) if n.startswith(".")])   # no temp leftovers
            # a path that cannot be a folder (a file in the way): refused before any download
            blocker = os.path.join(d, "file"); Path(blocker).write_text("x")
            hits = state["flash_hits"]
            sys.argv = ["backup.py", "--ip", "127.0.0.1", "--out", blocker]
            with redirect_stdout(io.StringIO()), contextlib.redirect_stderr(io.StringIO()), self.assertRaises(SystemExit) as e:
                backup.main()
            self.assertEqual(e.exception.code, 1)
            self.assertEqual(state["flash_hits"], hits)
            # read-only folder (root ignores mode bits, so skip then)
            ro = os.path.join(d, "ro"); os.mkdir(ro); os.chmod(ro, 0o500)
            try:
                if os.access(ro, os.W_OK):
                    self.skipTest("running as a user that can write anywhere")
                sys.argv = ["backup.py", "--ip", "127.0.0.1", "--out", ro]
                with redirect_stdout(io.StringIO()), contextlib.redirect_stderr(io.StringIO()), self.assertRaises(SystemExit) as e:
                    backup.main()
                self.assertEqual(e.exception.code, 1)
                self.assertEqual(state["flash_hits"], hits)
            finally:
                os.chmod(ro, 0o700)

    def test_backup_validation_failure_does_not_revert(self):
        global FLASH
        good = FLASH
        bad = bytearray(FLASH); bad[0x10000] = 0
        FLASH = bytes(bad)
        state.update(fail_once=False, reverted=False)
        try:
            with tempfile.TemporaryDirectory() as d:
                sys.argv = ["backup.py", "--ip", "127.0.0.1", "--out", d]
                out = io.StringIO()
                with redirect_stdout(out), self.assertRaises(SystemExit) as e:
                    backup.main()
                self.assertEqual(e.exception.code, 2)
                self.assertFalse(state["reverted"])
                self.assertIn("NOT sent back", out.getvalue())
        finally:
            FLASH = good


    # ---- set_wifi.py: moving a clock to another network without opening the case ----

    def _run_set_wifi(self, argv, answers):
        """Run main() with the prompts answered from `answers`; returns (exit code or None, stdout)."""
        state["set"] = {}
        state["reverted"] = False
        it = iter(answers)
        out = io.StringIO()
        code = None
        with mock.patch.object(sys, "argv", ["set_wifi.py"] + argv), \
             mock.patch.object(sys.stdin, "isatty", lambda: True), \
             mock.patch("builtins.input", lambda *a: next(it)), \
             mock.patch("getpass.getpass", lambda *a: next(it)), \
             mock.patch.object(set_wifi, "wait_for_stock", lambda ip, seconds=90: "SDC2 V1.2.0"), \
             redirect_stdout(out):
            try:
                set_wifi.main()
            except SystemExit as e:
                code = e.code
        return code, out.getvalue()

    def test_set_wifi_refuses_a_hostname(self):
        code, _ = self._run_set_wifi(["--ip", "clock.local"], [])
        self.assertEqual(code, 1)

    def test_set_wifi_wrong_token_changes_nothing(self):
        state["version"] = None   # our firmware: no stock /version
        code, _ = self._run_set_wifi(["--ip", "127.0.0.1", "--yes"], ["HomeNet", "secretpass", "wrongtoken"])
        self.assertEqual(code, 1)
        self.assertFalse(state["reverted"])
        self.assertEqual(state["set"], {})

    def test_set_wifi_reverts_then_sets_the_network(self):
        state["version"] = None
        code, out = self._run_set_wifi(["--ip", "127.0.0.1", "--yes"], ["HomeNet", "secretpass", "goodtoken"])
        self.assertIsNone(code)
        self.assertTrue(state["reverted"])
        self.assertEqual(state["set"].get("ssid"), "HomeNet")
        self.assertEqual(state["set"].get("password"), "secretpass")
        self.assertNotIn("secretpass", out)   # the password is never printed

    def test_set_wifi_rejects_a_short_password(self):
        state["version"] = "SDC2 V1.2.0"   # already on stock: no token needed
        code, _ = self._run_set_wifi(["--ip", "127.0.0.1", "--yes"], ["HomeNet", "short"])
        self.assertEqual(code, 1)
        self.assertEqual(state["set"], {})

    def test_set_wifi_allows_an_open_network(self):
        state["version"] = "SDC2 V1.2.0"
        code, _ = self._run_set_wifi(["--ip", "127.0.0.1", "--yes"], ["OpenNet", ""])
        self.assertIsNone(code)
        self.assertEqual(state["set"].get("ssid"), "OpenNet")
        self.assertEqual(state["set"].get("password"), "")


    def test_set_wifi_without_a_terminal_explains_itself(self):
        """Run with no TTY (a pipe, an agent's shell): it must say so, not raise EOFError from input()."""
        state["version"] = "SDC2 V1.2.0"
        state["set"] = {}
        err = io.StringIO()
        code = None
        with mock.patch.object(sys, "argv", ["set_wifi.py", "--ip", "127.0.0.1"]), \
             mock.patch.object(sys.stdin, "isatty", lambda: False), \
             contextlib.redirect_stderr(err), redirect_stdout(io.StringIO()):
            try:
                set_wifi.main()
            except SystemExit as e:
                code = e.code
        self.assertEqual(code, 1)
        self.assertIn("needs a terminal", err.getvalue())
        self.assertEqual(state["set"], {})


if __name__ == "__main__":
    unittest.main()
