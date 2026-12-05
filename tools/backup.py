#!/usr/bin/env python3
"""Download a full 4 MB backup of the clock's flash, then check it offline. Python standard library only.

  1. Install SDC2_deskclock_backup_vX.bin through the clock's own web page (Firmware Update).
  2. python3 tools/backup.py --ip 192.168.1.50
  3. The clock goes back to its stock firmware by itself (this script asks it to; the image also does it after 10 minutes).

  python3 tools/backup.py --check clock-backup-YYYYMMDD-HHMM.bin     # only check an existing backup, no network

The backup contains your Wi-Fi password. Keep it private: never post it, never commit it, never e-mail it.
"""
import argparse, datetime, hashlib, http.client, ipaddress, json, os, struct, sys, tempfile, time, zlib

FLASH_SIZE = 4 * 1024 * 1024
CHUNK = 64 * 1024
# name, type, subtype, offset, size: the stock layout (our image sits in app1)
LAYOUT = [("nvs", 1, 0x02, 0x9000, 0x5000), ("otadata", 1, 0x00, 0xE000, 0x2000),
          ("app0", 0, 0x10, 0x10000, 0xC0000), ("app1", 0, 0x11, 0xD0000, 0xC0000),
          ("spiffs", 1, 0x82, 0x190000, 0x270000)]
CHIP_ESP32C2 = 12
PORT = 80   # tests change this


def die(msg):
    print("error: " + msg, file=sys.stderr)
    sys.exit(1)


def request(ip, method, path, timeout=20):
    c = http.client.HTTPConnection(ip, PORT, timeout=timeout)
    try:
        c.request(method, path, headers={"Connection": "close"})
        r = c.getresponse()
        return r.status, r.read()
    finally:
        c.close()


def prepare_out(out):
    """Create the folder and prove we can write there BEFORE the 10-minute window is spent on a download."""
    try:
        os.makedirs(out, exist_ok=True)
        fd, probe = tempfile.mkstemp(prefix=".write-test-", dir=out)
        os.close(fd)
        os.remove(probe)
    except OSError as e:
        die("cannot write to --out folder %r (%s). Nothing was downloaded; the clock is untouched." % (out, e))


def save_private(path, data):
    """Write to a temp file in the same folder, then link it into place: atomic, mode 0600, never overwrites an older backup."""
    fd, tmp = tempfile.mkstemp(prefix=".partial-", dir=os.path.dirname(path) or ".")   # mkstemp is 0600
    try:
        with os.fdopen(fd, "wb") as f:
            f.write(data)
            f.flush()
            os.fsync(f.fileno())
        try:
            os.link(tmp, path)   # fails if the target exists
        except FileExistsError:
            raise
        except OSError:   # no hard links on this filesystem: plain rename after an existence check
            if os.path.exists(path):
                raise FileExistsError(path)
            os.rename(tmp, path)
    finally:
        if os.path.exists(tmp):
            os.remove(tmp)


def download(ip, retries):
    try:
        st, body = request(ip, "GET", "/status")
        info = json.loads(body)
    except (OSError, ValueError, http.client.HTTPException) as e:
        die("cannot read /status from %s (%s). Is the BACKUP image running? (/status must answer within 10 minutes of the install)" % (ip, e))
    if st != 200 or info.get("project") != "deskclock-backup":
        die("%s is not running the backup image (project=%r). Refusing." % (ip, info.get("project")))
    print("backup image %s found, %d s left before it returns to stock" % (info.get("version"), info.get("timer_ms_left", 0) // 1000))
    data = bytearray()
    for off in range(0, FLASH_SIZE, CHUNK):
        for attempt in range(1, retries + 1):
            try:
                st, body = request(ip, "GET", "/flash?off=%d&len=%d" % (off, CHUNK))
                if st == 200 and len(body) == CHUNK:
                    break
                err = "status %d, %d bytes" % (st, len(body))
            except (OSError, http.client.HTTPException) as e:
                err = str(e)
            print("  chunk 0x%06x attempt %d/%d failed: %s" % (off, attempt, retries, err))
            if attempt == retries:
                die("giving up at offset 0x%x; nothing was saved. Run it again." % off)
            time.sleep(min(2 * attempt, 10))
        data += body
        print("\r  %3d%%" % (len(data) * 100 // FLASH_SIZE), end="", flush=True)
    print()
    return bytes(data)


def check(data):
    """Offline validation. Returns (list of problems, list of notes)."""
    bad, notes = [], []
    if len(data) != FLASH_SIZE:
        return ["size is %d bytes, expected %d" % (len(data), FLASH_SIZE)], notes
    # partition table at 0x8000: 32-byte entries, magic 0xAA50, then an MD5 entry (0xEBEB) over the entries before it
    t = data[0x8000:0x9000]
    ents, i = [], 0
    while i + 32 <= len(t) and t[i:i + 2] == b"\xaa\x50":
        ty, sub, off, size = struct.unpack("<BBII", t[i + 2:i + 12])
        ents.append((t[i + 12:i + 28].split(b"\0")[0].decode("ascii", "replace"), ty, sub, off, size))
        i += 32
    if ents != LAYOUT:
        bad.append("partition table differs from the known layout: %s" % ents)
    elif t[i:i + 2] == b"\xeb\xeb":
        if hashlib.md5(t[:i]).digest() != t[i + 16:i + 32]:
            bad.append("partition table MD5 does not match")
    else:
        notes.append("partition table has no MD5 entry (fine)")
    # app0 (the stock firmware): image header magic 0xE9, chip id (offset 12) = 12 (ESP32-C2)
    h = data[0x10000:0x10000 + 24]
    if h[0] != 0xE9:
        bad.append("app0 magic is 0x%02x, expected 0xe9" % h[0])
    else:
        chip = struct.unpack("<H", h[12:14])[0]
        if chip != CHIP_ESP32C2:
            bad.append("app0 chip id is %d, expected 12 (ESP32-C2)" % chip)
        if not 1 <= h[1] <= 16:
            bad.append("app0 segment count %d looks wrong" % h[1])
    # NVS: 5 pages of 4096. A page is either erased (all 0xFF) or has state, seq, version 0xFE and a header CRC32 over bytes 4..27
    used = 0
    for n in range(5):
        p = data[0x9000 + n * 4096:0x9000 + (n + 1) * 4096]
        state = struct.unpack("<I", p[:4])[0]
        if state == 0xFFFFFFFF and p[:32] == b"\xff" * 32:
            continue
        used += 1
        if state not in (0xFFFFFFFE, 0xFFFFFFFC, 0xFFFFFFF8) or p[8] != 0xFE:
            bad.append("NVS page %d has no valid header (state 0x%08x, version 0x%02x)" % (n, state, p[8]))
        elif zlib.crc32(p[4:28], 0xFFFFFFFF) != struct.unpack("<I", p[28:32])[0]:
            bad.append("NVS page %d header CRC does not match" % n)
    if used == 0:
        bad.append("NVS holds no data at all")
    if b"nvs.net80211" not in data[0x9000:0xE000]:
        notes.append("no saved Wi-Fi namespace found in NVS (was Wi-Fi ever set up in the stock firmware?)")
    return bad, notes


def report(data):
    bad, notes = check(data)
    for n in notes:
        print("note: " + n)
    if bad:
        for b in bad:
            print("PROBLEM: " + b)
        return False
    print("checks passed: partition table, app0 header (ESP32-C2), NVS pages")
    return True


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--ip", help="the clock's IP address on your home network")
    ap.add_argument("--out", default=".", help="folder for the backup (default: here)")
    ap.add_argument("--retries", type=int, default=5, help="tries per 64 KB chunk (default 5)")
    ap.add_argument("--no-revert", action="store_true", help="do not ask the clock to go back to stock afterwards")
    ap.add_argument("--check", metavar="FILE", help="only validate an existing backup file")
    a = ap.parse_args()
    if a.check:
        with open(a.check, "rb") as f:
            sys.exit(0 if report(f.read()) else 1)
    if not a.ip:
        ap.error("--ip is required")
    try:
        ip = ipaddress.IPv4Address(a.ip)
    except ValueError:
        die("--ip must be an IPv4 address like 192.168.1.50")
    if not ip.is_private:
        die("%s is not a private (home network) address. Refusing." % ip)
    prepare_out(a.out)
    data = download(str(ip), max(1, a.retries))
    stamp = datetime.datetime.now().strftime("%Y%m%d-%H%M")
    path = os.path.join(a.out, "clock-backup-%s.bin" % stamp)
    for p, d in ((path, data), (path + ".sha256", ("%s  %s\n" % (hashlib.sha256(data).hexdigest(), os.path.basename(path))).encode())):
        try:
            save_private(p, d)
        except OSError as e:
            die("could not save %s (%s). The clock is still on the backup image (back to stock by itself within 10 minutes); "
                "fix the problem and run this again, or send POST /revert yourself." % (p, e))
    print("saved %s (+ .sha256)" % path)
    ok = report(data)
    if not ok:
        print("\nThe download did not validate, so the clock was NOT sent back to stock. Run this again to retry (the backup image stays "
              "up for 10 minutes after each boot), or revert it yourself:  curl -X POST http://%s/revert  (it also returns by itself)." % ip)
        print("WARNING: the file still contains your Wi-Fi password. Keep it private, or delete it.")
        sys.exit(2)
    if not a.no_revert:
        try:
            request(str(ip), "POST", "/revert", timeout=10)
            print("asked the clock to go back to its stock firmware (it restarts in a moment)")
        except (OSError, http.client.HTTPException) as e:
            print("could not ask the clock to revert (%s); it returns to stock by itself within 10 minutes" % e)
    print("\nWARNING: this file contains your Wi-Fi password. Keep it private: do not post, share, e-mail or commit it.")
    sys.exit(0 if ok else 2)


if __name__ == "__main__":
    main()
