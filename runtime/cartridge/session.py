"""Export the bundled game's session fields to its presentation hosts."""
import re
import sys
from pathlib import Path


def header(labels):
    if not labels.is_file():
        return "#define BATTLECITY_SESSION 0\n"
    # cc65 emits aliases for some addresses, so index by symbol name.
    addresses = {name: int(value, 16) for value, name in
                 re.findall(r"^al ([0-9a-fA-F]+) \._(\w+)$", labels.read_text(), re.M)}
    lines = ["#define BATTLECITY_SESSION 1"]
    for name in ("mode", "players", "demo"):
        address = addresses[name]
        if address >= 0x800:
            raise ValueError(f"{name} is outside NES internal RAM")
        lines.append(f"constexpr unsigned cartridge_{name} = {address};")
    return "\n".join(lines) + "\n"


if __name__ == "__main__":
    labels, output = map(Path, sys.argv[1:])
    generated = header(labels)
    if not output.exists() or output.read_text() != generated:
        output.write_text(generated)
