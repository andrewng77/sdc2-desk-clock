#!/usr/bin/env python3
"""Upload a DeskClock firmware image to a stock SDC2 clock through its own update page (OTA). Standard library only.

  python3 tools/install.py --ip 192.168.1.50 SDC2_deskclock_vX.bin

Safety checks, all of which must pass or nothing is uploaded:
  - the clock's /version starts with "SDC2 V1.2" (the ESP32-C2 "SD PRO" clock; anything else is refused);
  - the file name starts with "SDC2_" and ends in ".bin";
  - the file is an ESP32-C2 app image (magic 0xE9, chip id 12) with an app descriptor (magic 0xABCD5432), at most 778,240 bytes
    (the stock updater's limit; the app slot itself is 786,432);
  - you type "yes" (or pass --yes).
The clock must be running its STOCK firmware (to update, first go back to stock: see the README).
After the restart the tool asks the new firmware who it is and only then says "Done"; otherwise it says "uncertain".
"""
import argparse, http.client, ipaddress, json, os, re, struct, sys, time, uuid

MAX_SIZE = 778240   # the stock updater's limit (the app slot is 0xC0000 = 786,432)
DESC_OFF = 0x20     # esp_app_desc_t: 24-byte image header + 8-byte segment header, then the first segment starts with it
DESC_MAGIC = 0xABCD5432   # ESP_APP_DESC_MAGIC_WORD in esp_app_format/include/esp_app_desc.h
BACKUP_PROJECT = "deskclock-backup"   # what the backup image reports in /status (its descriptor says deskclock_backup)
PORT = 80   # tests change this


def die(msg):
    print("error: " + msg, file=sys.stderr)
    sys.exit(1)


def get(ip, path, timeout=10):
    c = http.client.HTTPConnection(ip, PORT, timeout=timeout)
    try:
        c.request("GET", path, headers={"Connection": "close"})
        r = c.getresponse()
        return r.status, r.read()
    finally:
        c.close()


def check_image(data, name):
    if not (name.startswith("SDC2_") and name.endswith(".bin")):
        die("file name must start with SDC2_ and end with .bin (the stock page insists on it)")
    if len(data) < 64 or data[0] != 0xE9 or struct.unpack("<H", data[12:14])[0] != 12:
        die("not an ESP32-C2 app image (magic 0xE9, chip id 12)")
    if len(data) > MAX_SIZE:
        die("image is %d bytes, the stock updater accepts at most %d" % (len(data), MAX_SIZE))
    return app_desc(data)


def app_desc(data):
    """(project_name, version, elf_sha256_hex) from esp_app_desc_t: magic, secure_version, 2 reserved, char version[32], char project_name[32],
    time[16], date[16], idf_ver[32], app_elf_sha256[32]."""
    if len(data) < DESC_OFF + 256 or struct.unpack("<I", data[DESC_OFF:DESC_OFF + 4])[0] != DESC_MAGIC:
        die("no app descriptor (magic 0xABCD5432) at offset 0x20: not an ESP-IDF app image")
    z = lambda b: b.split(b"\0")[0].decode("ascii", "replace")
    return z(data[DESC_OFF + 48:DESC_OFF + 80]), z(data[DESC_OFF + 16:DESC_OFF + 48]), data[DESC_OFF + 144:DESC_OFF + 176].hex()


def file_version(name):
    m = re.search(r"_v(\d+(?:\.\d+)*)\.bin$", name)
    return m.group(1) if m else None


def identify(ip, name, desc):
    """Ask the new firmware who it is. Returns True (it is the image we uploaded), False (answers, but not it) or None (silent)."""
    version = file_version(name)
    backup = name.startswith("SDC2_deskclock_backup")
    answered = False
    for path in ("/safety/status", "/status"):
        try:
            st, body = get(ip, path, timeout=5)
            info = json.loads(body)
        except (OSError, ValueError, http.client.HTTPException):
            continue
        if st != 200 or not isinstance(info, dict):
            continue
        answered = True
        if backup:
            if info.get("project") == BACKUP_PROJECT:
                return True
        else:
            sha = info.get("sha")
            if sha and desc[2].startswith(str(sha)):   # the main firmware reports the first 4 bytes of the image's ELF sha256
                return True
            if version and str(info.get("ver", info.get("version"))) == version and not sha:
                return True
    return False if answered else None


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--ip", required=True, help="the clock's IP address on your home network")
    ap.add_argument("--yes", action="store_true", help="do not ask for confirmation")
    ap.add_argument("image")
    a = ap.parse_args()
    try:
        ip = ipaddress.IPv4Address(a.ip)
    except ValueError:
        die("--ip must be an IPv4 address like 192.168.1.50")
    if not ip.is_private:
        die("%s is not a private (home network) address. Refusing." % ip)
    ip = str(ip)
    name = os.path.basename(a.image)
    with open(a.image, "rb") as f:
        data = f.read()
    desc = check_image(data, name)
    print("image: project %s, descriptor version %s, %d bytes" % (desc[0], desc[1], len(data)))
    try:
        st, body = get(ip, "/version")
    except (OSError, http.client.HTTPException) as e:
        die("cannot reach %s (%s)" % (ip, e))
    ver = body.decode("ascii", "replace").strip()
    if st != 200 or not ver.startswith("SDC2 V1.2"):
        die("/version says %r, not \"SDC2 V1.2...\". This is not a supported clock, or it is not running its stock firmware. Refusing." % ver[:40])
    print("clock %s runs stock firmware %s" % (ip, ver))
    print("about to upload %s (%d bytes) into the clock's second app slot. The stock firmware stays in place." % (name, len(data)))
    if not a.yes and input('type "yes" to continue: ').strip().lower() != "yes":
        die("cancelled")
    b = uuid.uuid4().hex
    head = ('--%s\r\nContent-Disposition: form-data; name="update"; filename="%s"\r\n'
            'Content-Type: application/octet-stream\r\n\r\n' % (b, name)).encode()
    body = head + data + ("\r\n--%s--\r\n" % b).encode()
    c = http.client.HTTPConnection(ip, PORT, timeout=120)
    try:
        c.request("POST", "/update_ota", body=body, headers={"Content-Type": "multipart/form-data; boundary=" + b})
        r = c.getresponse()
        reply = r.read()
        print("upload answered HTTP %d" % r.status)
        if r.status != 200 or reply.decode("ascii", "replace").strip() != "OK":
            die("the clock did not accept the upload (HTTP %d, %r). Nothing was installed; the stock firmware is still in place. "
                "Check the file and try again." % (r.status, reply[:40].decode("ascii", "replace")))
    except (OSError, http.client.HTTPException) as e:
        print("connection ended during or right after the upload (%s); the clock may already be restarting" % e)
    finally:
        c.close()
    print("waiting for the clock to restart (up to 3 minutes)...")
    t0 = time.time()
    seen = False
    while time.time() - t0 < 180:
        time.sleep(5)
        who = identify(ip, name, desc)
        if who:
            print("the new firmware answers and is the image you uploaded. Done.")
            return
        seen = seen or who is False
    if seen:
        print("uncertain: something answered, but it did not identify itself as %s. It may still be the stock firmware (the update "
              "may not have taken). Open the clock's page and check, then run this again if needed." % name)
    else:
        print("uncertain: no answer after 3 minutes. Power-cycle the clock and wait a minute. If it is back on stock, run this again. "
              "If it never comes up and you installed the MAIN firmware, use the unplug hatch (power it up 3 times, cutting the power "
              "within 10 s each time: see the README). The BACKUP image needs no hatch: it returns to stock by itself within 10 minutes.")
    sys.exit(3)


if __name__ == "__main__":
    main()
