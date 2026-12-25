#!/usr/bin/env python3
"""Generate C header embedding compiled Metal library bytes for C27LiquidBackboard."""
import sys
from pathlib import Path

def main():
    if len(sys.argv) != 3:
        raise SystemExit("Usage: embed_metallib.py <input.metallib> <output.h>")
    src = Path(sys.argv[1]).read_bytes()
    out = Path(sys.argv[2])
    out.parent.mkdir(parents=True, exist_ok=True)
    lines = [
        "#pragma once",
        "#include <stddef.h>",
        "#include <stdint.h>",
        f"static const size_t kCC27EmbeddedMetallibSize = {len(src)}u;",
        "static const uint8_t kCC27EmbeddedMetallib[] = {",
    ]
    for i in range(0, len(src), 16):
        chunk = ", ".join(f"0x{b:02x}" for b in src[i:i + 16])
        lines.append(f"    {chunk},")
    lines.append("};")
    out.write_text("\n".join(lines) + "\n", encoding="utf-8")
    print(f"Embedded {len(src)} bytes -> {out}")

if __name__ == "__main__":
    main()
