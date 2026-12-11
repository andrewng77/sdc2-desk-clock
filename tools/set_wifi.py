#!/usr/bin/env python3
"""Move a clock to a different Wi-Fi network, without opening the case or touching the unplug hatch. Standard library only.

  python3 tools/set_wifi.py --ip 192.168.1.50

Why this exists: our firmware has no Wi-Fi of its own. It reads the network the STOCK firmware saved, every boot. So the
way to move a clock is to hand control back to stock, tell stock the new network, and put our firmware back:

  1. POST /safety/revert with the device token      -> the clock restarts into stock
  2. GET  /api/set?key=ssid    (stock applies it at once)
  3. GET  /api/set?key=password
  4. upload our image again with tools/install.py   -> it comes back already "kept"

Use it to provision a clock onto a guest network before giving it away: our firmware reads stock's saved Wi-Fi at every
boot, so whatever network a clock was flashed over is sitting inside it when it is wrapped. See PROVISIONING section 6.

The network name and password are PROMPTED for, never passed as arguments: arguments end up in shell history and in the
process list (CLAUDE.md rule 8). The password is never printed, never logged and never written to a file.

This tool reverts firmware, so it asks before it does anything. Pass --yes to skip the question in a batch run.
After step 3 the clock drops off your network: it is on the NEW one, with stock running. Finish with install.py.
"""
import argparse, getpass, http.client, ipaddress, sys, time, urllib.parse

PORT = 80   # tests change this
STOCK_PREFIX = "SDC2 V1.2"


def die(msg):
    print("error: " + msg, file=sys.stderr)
    sys.exit(1)


def ask(prompt, secret=False):
    """A prompt that fails with an explanation rather than an EOFError traceback when there is no terminal.

    This tool is deliberately interactive: the network name, the password and the token are typed, never passed as
    arguments, so they stay out of shell history and the process list. That means it needs a real terminal -- running it
    somewhere without one (a pipe, a CI step, an agent's shell) must say so plainly instead of crashing."""
    if not sys.stdin.isatty():
        die("this needs a terminal: it prompts for the network name, the password and the token rather than taking them\n"
            "       as arguments, so they stay out of your shell history. Run it in a normal terminal window.")
    try:
        return getpass.getpass(prompt) if secret else input(prompt)
    except (EOFError, KeyboardInterrupt):
        print()
        die("stopped, nothing was changed")


def req(ip, method, path, token=None, timeout=10):
    """One request. Returns (status, body) or raises OSError."""
    c = http.client.HTTPConnection(ip, PORT, timeout=timeout)
    try:
        headers = {"X-Clock-Token": token} if token else {}
        c.request(method, path, headers=headers)
        r = c.getresponse()
        return r.status, r.read(4096).decode("utf-8", "replace")
    finally:
        c.close()


def version(ip, timeout=5):
    """Stock answers /version with 'SDC2 V1.2.x'. Ours answers something else, or refuses."""
    try:
        st, body = req(ip, "GET", "/version", timeout=timeout)
        return body.strip() if st == 200 else ""
    except OSError:
        return ""


def wait_for_stock(ip, seconds=90):
    """Poll until /version says stock. Returns the version string, or '' on timeout."""
    deadline = time.time() + seconds
    while time.time() < deadline:
        v = version(ip)
        if v.startswith(STOCK_PREFIX):
            return v
        time.sleep(2)
    return ""


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--ip", required=True, help="the clock's current address")
    ap.add_argument("--token", help="device token (omit to be prompted; needed only if our firmware is running)")
    ap.add_argument("--yes", action="store_true", help="do not ask for confirmation")
    a = ap.parse_args()

    try:
        ipaddress.ip_address(a.ip)
    except ValueError:
        die("--ip must be a plain address, not a name: " + a.ip)

    v = version(a.ip)
    on_stock = v.startswith(STOCK_PREFIX)
    if not v:
        print("The clock did not answer /version. If our firmware is running that is normal; checking /status...")
        try:
            st, _ = req(a.ip, "GET", "/status")
            if st not in (200, 403):
                die("no answer from %s - is the address right and the clock on this network?" % a.ip)
        except OSError as e:
            die("cannot reach %s (%s)" % (a.ip, e))
    print("At %s: %s" % (a.ip, v if v else "our firmware (no stock /version)"))

    # What is about to happen, in the user's words, before anything is done.
    print()
    print("This will:")
    if not on_stock:
        print("  1. send the clock back to the STOCK firmware (it restarts; our image stays in its slot)")
    print("  %d. give stock the new network name and password" % (2 if not on_stock else 1))
    print("  %d. leave the clock on the NEW network, running stock" % (3 if not on_stock else 2))
    print()
    print("Afterwards, put our firmware back with:")
    print("     python3 tools/install.py --ip <the clock's new address> SDC2_deskclock_vX.Y.bin")
    print()
    if not a.yes and ask("Go ahead? type yes: ").strip() != "yes":
        die("stopped, nothing was changed")

    ssid = ask("Network name (SSID): ").strip()
    if not ssid or len(ssid) > 32:
        die("the network name must be 1 to 32 characters")
    password = ask("Password (leave empty for an open network): ", secret=True)
    if password and not 8 <= len(password) <= 63:
        die("a Wi-Fi password is 8 to 63 characters (or empty for an open network)")

    if not on_stock:
        token = a.token or ask("Device token: ", secret=True)
        if not token:
            die("a token is needed to send the clock back to stock (pair it, or use the unplug hatch)")
        try:
            st, body = req(a.ip, "POST", "/safety/revert", token=token)
        except OSError as e:
            die("revert request failed (%s)" % e)
        if st == 401:
            die("the clock refused that token (401). Check it, or use the unplug hatch instead")
        if st != 200:
            die("revert answered %d: %s" % (st, body.strip()[:120]))
        print("Reverting... waiting for stock to come up (up to 90 s)")
        v = wait_for_stock(a.ip)
        if not v:
            die("stock did not appear at %s within 90 s. The clock may have taken a new address: check your router" % a.ip)
        print("Stock is up: " + v)

    for key, value in (("ssid", ssid), ("password", password)):
        q = urllib.parse.urlencode({"key": key, "value": value})
        try:
            st, body = req(a.ip, "GET", "/api/set?" + q)
        except OSError as e:
            # Setting the SSID can drop the clock off this network before the reply arrives; that is success, not failure.
            if key == "password":
                print("The clock stopped answering while setting the password - that usually means it has already moved.")
                break
            die("could not set %s (%s)" % (key, e))
        if st != 200:
            die("stock answered %d when setting %s" % (st, key))
        print("set %s" % key)   # the value is deliberately not printed

    print()
    print("Done. The clock is now joining the new network, with STOCK running.")
    print("Find its new address in your router, then put our firmware back:")
    print("     python3 tools/install.py --ip <new address> SDC2_deskclock_vX.Y.bin")
    print("If it does not appear, the network name or password was wrong: plug it out and in,")
    print("scan the QR code it shows, and set the network from your phone.")


if __name__ == "__main__":
    main()
