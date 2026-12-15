"""Queue a sealed Pico text offer locally for manual review and printing."""
import argparse
import hashlib
import http.client
import ipaddress
import socket
import os
from pathlib import Path
import re
import tempfile


def queue(fetch, folder):
    meta = fetch("status/pico/mac").strip()
    fields = re.fullmatch(rb"FILE id ([0-9]{1,12}) name ([A-Za-z0-9_-]{1,8}\.[Tt][Xx][Tt]) size ([0-9]{1,4}) received \3 sealed ([0-9a-f]{64})", meta)
    if not fields or not 1 <= int(fields[3]) <= 4096:
        raise ValueError("Expected a sealed, complete TXT offer")
    data = fetch("raw/pico/mac/" + fields[1].decode())
    digest = hashlib.sha256(data).hexdigest()
    if len(data) != int(fields[3]) or digest.encode() != fields[4]:
        raise ValueError("Incomplete or changed offer")
    if any(b not in (9,10,13) and not 32 <= b <= 126 for b in data):
        raise ValueError("Only printable ASCII text is supported")
    folder.mkdir(mode=0o700, parents=True, exist_ok=True)
    dest = folder / (fields[1].decode() + "-" + digest + ".txt")
    with tempfile.NamedTemporaryFile(dir=folder) as tmp:
        tmp.write(data)
        tmp.flush()
        os.fsync(tmp.fileno())
        os.link(tmp.name, dest)
    return dest


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("folder", type=Path)
    p.add_argument("--host", default="127.0.0.1", help="Local IPv4 used by the relay")
    p.add_argument("--port", type=int, default=8766)
    args = p.parse_args()
    host = ipaddress.IPv4Address(args.host)
    if not host.is_private or host.is_unspecified or host.is_link_local:
        p.error("Only the local private relay address is supported")
    with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as probe:
        probe.bind((str(host), 0))
    room = os.environ["HB_LINK_ROOM"]
    if not re.fullmatch("[0-9a-f]{16}", room):
        p.error("Set HB_LINK_ROOM to the local relay room identifier")

    def fetch(path):
        conn = http.client.HTTPConnection(str(host), args.port, timeout=5)
        try:
            conn.request("GET", "/h/" + room + "/f/" + path)
            response = conn.getresponse()
            if response.status != 200:
                raise ValueError("Relay request failed")
            return response.read(4097)
        finally:
            conn.close()
    print(queue(fetch, args.folder))


if __name__ == "__main__":
    main()
