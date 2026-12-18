"""Stage checked 4.0 development artifacts. Never tags or publishes."""
from pathlib import Path
import hashlib
import struct
import subprocess
import tempfile
import zipfile

BOARDS = {
    "pico": ("build", "PicoOS.uf2", 0xe48bff56, 0x10200000),
    "pico2": ("build-pico2", "PicoOS_pico2.uf2", 0xe48bff59, 0x10400000),
    "pico2w": ("build-pico2w", "PicoOS_pico2w.uf2", 0xe48bff59, 0x103fd000),
}


def check(data, family, end):
    if not data or len(data) % 512:
        raise ValueError("Incomplete UF2")
    address = 0x10000000
    for i in range(0, len(data), 512):
        fields = struct.unpack_from("<8I", data, i)
        if fields != (0x0a324655, 0x9e5d5157, 0x2000, address, 256,
                      i // 512, len(data) // 512, family):
            raise ValueError(f"Unexpected block at offset {i}")
        if struct.unpack_from("<I", data, i+508)[0] != 0x0ab16f30:
            raise ValueError("Missing UF2 end marker")
        address += 256
        if address > end:
            raise ValueError("Firmware overlaps reserved flash")
    return address


def main():
    version = Path("VERSION").read_text().strip()
    if version != "4.0.0":
        raise ValueError("Use only for the 4.0 Alpha")
    output = Path("build") / f"satchel-{version}-alpha"
    assets = {}
    with tempfile.TemporaryDirectory() as tmp:
        for board, (folder, name, family, limit) in BOARDS.items():
            root = Path("picocalc") / folder
            data = (root / name).read_bytes()
            end = check(data, family, limit)
            elf = root / "PicoOS.elf"
            symbols = subprocess.check_output(["arm-none-eabi-nm", elf], text=True)
            address, = [int(s.split()[0],16) for s in symbols.splitlines()
                        if s.endswith(" __flash_binary_end")]
            if not end-256 < address <= end:
                raise ValueError("ELF and UF2 bounds differ")
            rebuilt = Path(tmp) / name
            subprocess.run(["picotool", "uf2", "convert", "--quiet", elf, rebuilt,
                            "--family", "rp2040" if board=="pico" else "rp2350-arm-s"],check=True)
            if rebuilt.read_bytes() != data:
                raise ValueError("UF2 conversion mismatch")
            print(board, "ELF end", hex(address), "UF2 end", hex(end))
            assets[f"SatchelOS_{version}-alpha_{board}.uf2"] = data
    pack = Path("build/sd_starter_pack.zip")
    with zipfile.ZipFile(pack) as archive:
        if not archive.namelist() or archive.testzip():
            raise ValueError("Invalid starter pack")
    assets[pack.name] = pack.read_bytes()
    output.mkdir(exist_ok=True)
    hashes = []
    for name, data in assets.items():
        (output/name).write_bytes(data)
        hashes.append(f"{hashlib.sha256(data).hexdigest()}  {name}\n")
    (output/"SHA256SUMS").write_text("".join(hashes))


if __name__ == "__main__":
    main()
