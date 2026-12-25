#!/usr/bin/env python3
"""Generate compact 16px Unicode bitmap font from upstream rockbox/fonts/16-GNU-Unifont.bdf."""
import sys
from pathlib import Path

RANGES = (
    (0x0020, 0x024F),  # ASCII + Latin-1 + Latin Extended-A/B
    (0x2000, 0x206F),  # General Punctuation (em-dash, curly quotes, ellipsis)
    (0x3000, 0x30FF),  # CJK Punctuation + Hiragana + Katakana
    (0x4E00, 0x9FFF),  # CJK Unified Ideographs (Traditional + Simplified)
    (0xFF00, 0xFFEF),  # Fullwidth ASCII & Punctuation
)

ASCENT = 14  # 16-GNU-Unifont.bdf: FONT_ASCENT 14, FONT_DESCENT 2


def wanted(cp: int) -> bool:
    for lo, hi in RANGES:
        if lo <= cp <= hi:
            return True
    return False


def main() -> None:
    bdf_path = Path(sys.argv[1])
    out_path = Path(sys.argv[2])
    out_path.parent.mkdir(parents=True, exist_ok=True)

    glyphs = []  # (cp, width, bytes_data)
    text = bdf_path.read_text(encoding="latin1")
    for block in text.split("\nSTARTCHAR ")[1:]:
        cp = -1
        bbx = (8, 16, 0, -2)
        dwidth = 0
        in_bm = False
        rows = []
        for line in block.splitlines():
            if line.startswith("ENCODING "):
                cp = int(line.split()[1])
                if not wanted(cp):
                    cp = -1
                    break
            elif line.startswith("DWIDTH "):
                dwidth = int(line.split()[1])
            elif line.startswith("BBX "):
                parts = line.split()
                bbx = (int(parts[1]), int(parts[2]), int(parts[3]), int(parts[4]))
            elif line == "BITMAP":
                in_bm = True
            elif line == "ENDCHAR":
                break
            elif in_bm:
                rows.append(line.strip())
        if cp < 0:
            continue

        bw, bh, xoff, yoff = bbx
        adv = dwidth if dwidth > 0 else (bw + max(0, xoff))
        # CJK / fullwidth ranges and wide bounding boxes are 16px; Latin/ASCII are 8px
        is_wide = (adv > 8) or (bw > 8) or (cp >= 0x3000)
        width = 16 if is_wide else 8
        bpr = 2 if width == 16 else 1
        data = bytearray(16 * bpr)

        top = ASCENT - (bh + yoff)
        for i, h in enumerate(rows):
            dst_r = top + i
            if dst_r < 0 or dst_r >= 16 or not h:
                continue
            # BDF row hex is left-aligned to multiples of 8 bits
            bits_in_hex = len(h) * 4
            val = int(h, 16)
            # Align to MSB of a 16-bit cell
            if bits_in_hex < 16:
                val <<= (16 - bits_in_hex)
            elif bits_in_hex > 16:
                val >>= (bits_in_hex - 16)
            if xoff > 0:
                val >>= xoff
            elif xoff < 0:
                val = (val << (-xoff)) & 0xFFFF
            if bpr == 1:
                data[dst_r] = (val >> 8) & 0xFF
            else:
                data[dst_r * 2] = (val >> 8) & 0xFF
                data[dst_r * 2 + 1] = val & 0xFF

        glyphs.append((cp, width, bytes(data)))

    glyphs.sort(key=lambda g: g[0])

    blob = bytearray()
    meta = []  # (cp, offset, width)
    for cp, width, data in glyphs:
        meta.append((cp, len(blob), width))
        blob.extend(data)

    with out_path.open("w", encoding="ascii") as f:
        f.write("/* Auto-generated from rockbox/fonts/16-GNU-Unifont.bdf */\n")
        f.write("#include <stdint.h>\n\n")
        f.write(f"const uint32_t rb_unifont_count = {len(meta)}u;\n\n")
        f.write("const uint16_t rb_unifont_cp[] = {\n")
        for i in range(0, len(meta), 12):
            f.write("  " + ",".join(f"0x{m[0]:04x}" for m in meta[i:i+12]) + ",\n")
        f.write("};\n\n")
        f.write("/* bit 31 = wide(16px), bits 30..0 = byte offset in rb_unifont_bits */\n")
        f.write("const uint32_t rb_unifont_off[] = {\n")
        for i in range(0, len(meta), 8):
            vals = [(m[1] | (0x80000000 if m[2] == 16 else 0)) for m in meta[i:i+8]]
            f.write("  " + ",".join(f"0x{v:08x}u" for v in vals) + ",\n")
        f.write("};\n\n")
        f.write("const uint8_t rb_unifont_bits[] = {\n")
        for i in range(0, len(blob), 16):
            f.write("  " + ",".join(f"0x{b:02x}" for b in blob[i:i+16]) + ",\n")
        f.write("};\n")

    print(f"Generated {out_path}: {len(meta)} glyphs, {len(blob):,} bitmap bytes")


if __name__ == "__main__":
    main()
