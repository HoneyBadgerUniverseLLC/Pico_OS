from pathlib import Path
import tempfile
from print_queue import queue, hashlib

data = b"Satchel test\n"
def fetch(path):
    if path == "status/pico/mac":
        return ("FILE id 1 name TEST.TXT size 13 received 13 sealed " + hashlib.sha256(data).hexdigest()).encode()
    assert path == "raw/pico/mac/1"
    return data

with tempfile.TemporaryDirectory() as d:
    folder = Path(d)
    for payload in [b'', data[:-1], b'x' * len(data)]:
        try:
            queue(lambda path: fetch(path) if path.startswith("status") else payload, folder)
        except ValueError:
            pass
        else:
            raise AssertionError("incomplete offer accepted")
        assert not list(folder.iterdir())
    saved = queue(fetch, folder)
    assert saved.read_bytes() == data
    try:
        queue(fetch, folder)
    except FileExistsError:
        pass
    else:
        raise AssertionError("duplicate offer replaced prior job")
    assert saved.read_bytes() == data
print("PASS interrupted offers, retry, digest and duplicate protection")
