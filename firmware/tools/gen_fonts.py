#!/usr/bin/env python3
"""Generate baseline-aligned 1bpp bitmap font tables for ST7789V UI."""
import os
from PIL import Image, ImageDraw, ImageFont

FONT_BAHN = r"C:\Windows\Fonts\bahnschrift.ttf"
FONT_CONSOLA = r"C:\Windows\Fonts\consolab.ttf"

# Single-byte custom glyph codes for special symbols (keeps strlen() exact)
CH_DEG = 0x7E  # '~' slot -> degree sign '°'
CH_OHM = 0x7F  # DEL slot -> ohm sign 'Ω'


def load_bahn(size: int, weight: str) -> ImageFont.FreeTypeFont:
    f = ImageFont.truetype(FONT_BAHN, size)
    try:
        f.set_variation_by_name(weight)
    except Exception:
        pass
    return f


def rasterize_baseline(
    font: ImageFont.FreeTypeFont,
    ch: str,
    w: int,
    h: int,
    baseline_y: int,
    thresh: int = 112,
    fit_horiz: bool = True,
) -> bytes:
    img = Image.new("L", (w, h), 0)
    if ch != " ":
        tmp = Image.new("L", (w * 3, h * 2), 0)
        tdraw = ImageDraw.Draw(tmp)
        bb = tdraw.textbbox((0, 0), ch, font=font, anchor="ls")
        tw = bb[2] - bb[0]
        tx = (tmp.width - tw) // 2 - bb[0]
        ty = baseline_y
        tdraw.text((tx, ty), ch, fill=255, font=font, anchor="ls")

        bx0, by0, bx1, by1 = tdraw.textbbox((tx, ty), ch, font=font, anchor="ls")
        if fit_horiz and (bx1 - bx0) > w:
            strip = tmp.crop((bx0, 0, bx1, h)).resize((w, h), Image.BILINEAR)
            img.paste(strip, (0, 0))
        else:
            ox = (bx0 + bx1 - w) // 2
            img = tmp.crop((ox, 0, ox + w, h))

    row_bytes = (w + 7) // 8
    out = bytearray()
    for py in range(h):
        for rb in range(row_bytes):
            b = 0
            for bit in range(8):
                px = rb * 8 + bit
                if px < w and img.getpixel((px, py)) >= thresh:
                    b |= 0x80 >> bit
            out.append(b)
    return bytes(out)


def main() -> None:
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    h_path = os.path.join(root, "App", "Inc", "ui_fonts.h")
    c_path = os.path.join(root, "App", "Src", "ui_fonts.c")

    f_big = load_bahn(29, "Bold")
    f_cap = load_bahn(18, "Bold")
    f_val = load_bahn(17, "Bold")
    f_med = ImageFont.truetype(FONT_CONSOLA, 14)

    big_chars = "0123456789.-NUL "
    cap_chars = "UIVAPWRNCELOT<>!SB/ HDGMKFX-"
    val_chars = "0123456789.:-+% VAWmCkROPEHNs~\x7f"
    med_chars = [chr(c) for c in range(32, 128)]  # 0x20..0x7F (0x7E=deg, 0x7F=ohm)

    def glyph_for_code(c: str) -> str:
        o = ord(c)
        if o == CH_DEG:
            return "\u00b0"
        if o == CH_OHM:
            return "\u03a9"
        return c

    big_data = [rasterize_baseline(f_big, glyph_for_code(c), 20, 28, baseline_y=25, thresh=112) for c in big_chars]
    cap_data = [rasterize_baseline(f_cap, glyph_for_code(c), 11, 18, baseline_y=15, thresh=110) for c in cap_chars]
    val_data = [rasterize_baseline(f_val, glyph_for_code(c), 9, 16, baseline_y=13, thresh=112) for c in val_chars]
    med_data = [rasterize_baseline(f_med, glyph_for_code(c), 8, 14, baseline_y=11, thresh=102) for c in med_chars]

    # Deduplicate cap_chars while preserving order
    seen = []
    cap_dedup_chars = []
    cap_dedup_data = []
    for ch, gd in zip(cap_chars, cap_data):
        if ch not in seen:
            seen.append(ch)
            cap_dedup_chars.append(ch)
            cap_dedup_data.append(gd)
    cap_chars_s = "".join(cap_dedup_chars)
    cap_data = cap_dedup_data

    with open(h_path, "w", encoding="utf-8", newline="\n") as fh:
        fh.write(
            "/**\n"
            " * @file ui_fonts.h\n"
            " * @brief Auto-generated baseline-aligned 1bpp bitmap font tables.\n"
            " */\n"
            "#ifndef UI_FONTS_H\n"
            "#define UI_FONTS_H\n\n"
            "#include <stdint.h>\n\n"
            "#define FONT_BIG_W 20U\n"
            "#define FONT_BIG_H 28U\n"
            "#define FONT_CAP_W 11U\n"
            "#define FONT_CAP_H 18U\n"
            "#define FONT_VAL_W 9U\n"
            "#define FONT_VAL_H 16U\n"
            "#define FONT_MED_W 8U\n"
            "#define FONT_MED_H 14U\n\n"
            "/* Single-byte special glyph codes (mapped inside FONT_VAL and FONT_MED) */\n"
            "#define UI_CH_DEG  '~'\n"
            "#define UI_CH_OHM  '\\x7F'\n\n"
            "const uint8_t *ui_font_big_glyph(char ch);\n"
            "const uint8_t *ui_font_cap_glyph(char ch);\n"
            "const uint8_t *ui_font_val_glyph(char ch);\n"
            "const uint8_t *ui_font_med_glyph(char ch);\n\n"
            "#endif /* UI_FONTS_H */\n"
        )

    def c_escape(s: str) -> str:
        return s.replace("\\", "\\\\").replace('"', '\\"').replace("\x7f", "\\x7F")

    with open(c_path, "w", encoding="utf-8", newline="\n") as fc:
        fc.write('#include "ui_fonts.h"\n#include <stddef.h>\n\n')

        def emit_table(name: str, glyphs: list[bytes], stride: int) -> None:
            fc.write(f"static const uint8_t {name}[][{stride}] = {{\n")
            for g in glyphs:
                hex_str = ", ".join(f"0x{b:02X}" for b in g)
                fc.write(f"  {{{hex_str}}},\n")
            fc.write("};\n\n")

        emit_table("g_big_glyphs", big_data, len(big_data[0]))
        emit_table("g_cap_glyphs", cap_data, len(cap_data[0]))
        emit_table("g_val_glyphs", val_data, len(val_data[0]))
        emit_table("g_med_glyphs", med_data, len(med_data[0]))

        fc.write(f'static const char g_big_map[] = "{c_escape(big_chars)}";\n')
        fc.write(f'static const char g_cap_map[] = "{c_escape(cap_chars_s)}";\n')
        fc.write(f'static const char g_val_map[] = "{c_escape(val_chars)}";\n\n')

        fc.write(
            "static const uint8_t *lookup(const char *map, size_t stride, const uint8_t *base, char ch) {\n"
            "  for (size_t i = 0U; map[i] != '\\0'; i++) {\n"
            "    if (map[i] == ch) return base + i * stride;\n"
            "  }\n"
            "  return NULL;\n"
            "}\n\n"
            "const uint8_t *ui_font_big_glyph(char ch) {\n"
            "  return lookup(g_big_map, sizeof(g_big_glyphs[0]), &g_big_glyphs[0][0], ch);\n"
            "}\n\n"
            "const uint8_t *ui_font_cap_glyph(char ch) {\n"
            "  return lookup(g_cap_map, sizeof(g_cap_glyphs[0]), &g_cap_glyphs[0][0], ch);\n"
            "}\n\n"
            "const uint8_t *ui_font_val_glyph(char ch) {\n"
            "  return lookup(g_val_map, sizeof(g_val_glyphs[0]), &g_val_glyphs[0][0], ch);\n"
            "}\n\n"
            "const uint8_t *ui_font_med_glyph(char ch) {\n"
            "  uint8_t u = (uint8_t)ch;\n"
            "  if (u < 32U || u > 127U) u = 32U;\n"
            "  return g_med_glyphs[u - 32U];\n"
            "}\n"
        )

    total_bytes = (
        sum(len(x) for x in big_data)
        + sum(len(x) for x in cap_data)
        + sum(len(x) for x in val_data)
        + sum(len(x) for x in med_data)
    )
    print(
        f"Generated ui_fonts.c/.h: big={sum(len(x) for x in big_data)}B, "
        f"cap={sum(len(x) for x in cap_data)}B, val={sum(len(x) for x in val_data)}B, "
        f"med={sum(len(x) for x in med_data)}B, total={total_bytes}B"
    )


if __name__ == "__main__":
    main()
