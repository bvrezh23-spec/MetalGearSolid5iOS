#!/usr/bin/env python3
"""Copy Metal Gear Solid V: The Phantom Pain's four install packages out of Disc 1's image.

The app reads them in place from its Documents folder, under their own names (4B4E085E0F0000A1 to
4B4E085E0F0000A4).
"""

import argparse
import hashlib
from pathlib import Path
import sys

TOOLS = Path(__file__).resolve().parent
sys.path.insert(0, str(TOOLS))
from verify_disc import DiscImage

PACKAGES = {
    "4B4E085E0F0000A1": (1561509888, "a5207aee64cf7c1855132851b2c1520b4e72244f59ae264b297986d565d041a9"),
    "4B4E085E0F0000A2": (1959141376, "c2aa9f4707b34ee86cc3a6ceda7c1cc6f1a7a15000e2a8d465f1c52dd8f77afd"),
    "4B4E085E0F0000A3": (1011675136, "bde1a298b8b74bd3378517157933aa283639ca133248638211f744df0bf5ee22"),
    "4B4E085E0F0000A4": (1341116416, "d42e6c6cf56db57ac15c616482d592985208917b7809581ff938bc7c29b24bca"),
}


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("install_disc", type=Path, help="Disc 1's ISO")
    parser.add_argument("destination", type=Path, help="folder to write the packages into")
    args = parser.parse_args()
    try:
        with args.install_disc.open("rb") as stream:
            image = DiscImage(stream, args.install_disc.stat().st_size)
            args.destination.mkdir(parents=True, exist_ok=True)
            for name, (size, sha256) in PACKAGES.items():
                # find_file reports a missing file, as on Disc 2, which has no packages.
                entry = image.find_file(f"content/0000000000000000/4b4e085e/00000002/{name}")
                if entry.length != size:
                    raise ValueError(f"unexpected size {entry.length} for {name}")
                target = args.destination / name
                digest = hashlib.sha256()
                stream.seek(entry.offset)
                left = entry.length
                with target.open("wb") as out:
                    while left:
                        block = stream.read(min(left, 64 << 20))
                        if not block:
                            raise ValueError("the image ended inside a package")
                        digest.update(block)
                        out.write(block)
                        left -= len(block)
                if digest.hexdigest() != sha256:
                    target.unlink()
                    raise ValueError(f"{name} differs from the one this port was tested with")
                print(f"Wrote {target} ({size} bytes)")
    except (OSError, ValueError) as exc:
        parser.exit(1, f"FAIL: {exc}\n")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
