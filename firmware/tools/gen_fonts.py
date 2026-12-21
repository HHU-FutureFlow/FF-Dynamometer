#!/usr/bin/env python3
"""Generate compact 1bpp bitmap font tables for ST7789V FRME-PM-01A UI."""
import os
from PIL import Image, ImageDraw, ImageFont

FONT_BOLD = r"C:\Windows\Fonts\consolab.ttf"
FONT_SANS = r"C:\Windows\Fonts\segoeuib.ttf"


def rasterize_glyph(font, ch: str, w: int, h: int, y_off: int = 0, fit_horiz: bool = False) -> bytes:
    if fit_horiz and ch != " ":
        tmp = Image.new("L", (w * 3, h), 0)
        tdraw = ImageDraw.Draw(tmp)
        bbox = tdraw.textbbox((0, 0), ch, font=font)
        tw = bbox[2] - bbox[0]
        th = bbox[3] - bbox[1]
        tx = (tmp.width - tw) // 2 - bbox[0]
        ty = (h - th) // 2 - bbox[1] + y_off
        tdraw.text((tx, ty), ch, fill=255, font=font)
        bx0, _, bx1, _ = tdraw.textbbox((tx, ty), ch, font=font)
        max_w = max(1, w - 1)
        if bx1 - bx0 > max_w:
            strip = tmp.crop((bx0, 0, bx1, h)).resize((max_w, h), Image.BILINEAR)
            img = Image.new("L", (w, h), 0)
            img.paste(strip, ((w - max_w) // 2, 0))
        else:
            ox = (bx0 + bx1 - w) // 2
            img = tmp.crop((ox, 0, ox + w, h))
    else:
        img = Image.new("L", (w, h), 0)
        draw = ImageDraw.Draw(img)
        bbox = draw.textbbox((0, 0), ch, font=font)
        tw = bbox[2] - bbox[0]
        th = bbox[3] - bbox[1]
        x = (w - tw) // 2 - bbox[0]
        y = (h - th) // 2 - bbox[1] + y_off
        draw.text((x, y), ch, fill=255, font=font)

    row_bytes = (w + 7) // 8
    out = bytearray()
    for py in range(h):
        for rb in range(row_bytes):
            b = 0
            for bit in range(8):
                px = rb * 8 + bit
                if px < w and img.getpixel((px, py)) >= 110:
                    b |= (0x80 >> bit)
            out.append(b)
    return bytes(out)


def main() -> None:
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    h_path = os.path.join(root, "App", "Inc", "ui_fonts.h")
    c_path = os.path.join(root, "App", "Src", "ui_fonts.c")

    f_big = ImageFont.truetype(FONT_BOLD, 28)
    f_cap = ImageFont.truetype(FONT_SANS, 19)
    f_med = ImageFont.truetype(FONT_BOLD, 14)

    big_chars = "0123456789.-NUL "
    cap_chars = "UIVAPWRNCELOT<>!SB/ HDGMKFX"
    med_chars = [chr(c) for c in range(32, 127)]

    big_data = [rasterize_glyph(f_big, c, 20, 28) for c in big_chars]
    cap_data = [rasterize_glyph(f_cap, c, 12, 20, fit_horiz=True) for c in cap_chars]
    med_data = [rasterize_glyph(f_med, c, 7, 14) for c in med_chars]

    with open(h_path, "w", encoding="utf-8", newline="\n") as fh:
        fh.write(
            "#ifndef UI_FONTS_H\n"
            "#define UI_FONTS_H\n\n"
            "#include <stdint.h>\n\n"
            "#define FONT_BIG_W 20U\n"
            "#define FONT_BIG_H 28U\n"
            "#define FONT_CAP_W 12U\n"
            "#define FONT_CAP_H 20U\n"
            "#define FONT_MED_W 7U\n"
            "#define FONT_MED_H 14U\n\n"
            "const uint8_t *ui_font_big_glyph(char ch);\n"
            "const uint8_t *ui_font_cap_glyph(char ch);\n"
            "const uint8_t *ui_font_med_glyph(char ch);\n\n"
            "#endif /* UI_FONTS_H */\n"
        )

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
        emit_table("g_med_glyphs", med_data, len(med_data[0]))

        fc.write(f'static const char g_big_map[] = "{big_chars}";\n')
        fc.write(f'static const char g_cap_map[] = "{cap_chars}";\n\n')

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
            "const uint8_t *ui_font_med_glyph(char ch) {\n"
            "  if (ch < 32 || ch > 126) ch = ' ';\n"
            "  return g_med_glyphs[(uint8_t)(ch - 32)];\n"
            "}\n"
        )

    total_bytes = sum(len(x) for x in big_data) + sum(len(x) for x in cap_data) + sum(len(x) for x in med_data)
    print(f"Generated ui_fonts.c/.h: total font bitmap = {total_bytes} bytes")


if __name__ == "__main__":
    main()
