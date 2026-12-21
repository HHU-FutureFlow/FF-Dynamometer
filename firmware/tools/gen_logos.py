#!/usr/bin/env python3
"""Generate compact anti-aliased RLE boot logo assets for ST7789V (320x172).

Encodings:
  - 2bpp RLE (`ff_mark`, `ff_word`): byte = [lvl:2][count-1:6], lvl in 0..3, count 1..64.
  - Tagged 2bpp RLE (`tf_logo`):     byte = [tag:1][lvl:2][count-1:5],
      tag=0 -> text (white), tag=1 -> corner brackets (cyan), count 1..32.
"""
import argparse
import os
from collections import deque
import numpy as np
from PIL import Image


# Target display dimensions (320x172 ST7789V)
FF_W, FF_MARK_H, FF_WORD_H = 144, 70, 16
TF_W = 172


def crop_alpha(im: Image.Image, thresh: int = 10) -> Image.Image:
    a = np.array(im)[:, :, 3]
    ys, xs = np.where(a > thresh)
    return im.crop((int(xs.min()), int(ys.min()), int(xs.max()) + 1, int(ys.max()) + 1))


def split_row_bands(alpha: np.ndarray, thresh: int = 10) -> list[tuple[int, int]]:
    row_has = (alpha > thresh).any(axis=1)
    bands = []
    start = None
    for y, v in enumerate(row_has):
        if v and start is None:
            start = y
        elif not v and start is not None:
            bands.append((start, y))
            start = None
    if start is not None:
        bands.append((start, len(row_has)))
    return bands


def to_2bpp(alpha: np.ndarray) -> np.ndarray:
    return ((alpha.astype(np.uint16) * 3 + 127) // 255).astype(np.uint8)


def encode_2bpp_rle(arr: np.ndarray) -> bytes:
    flat = arr.flatten()
    out = bytearray()
    i = 0
    n = len(flat)
    while i < n:
        lvl = int(flat[i]) & 0x03
        run = 1
        while i + run < n and (int(flat[i + run]) & 0x03) == lvl and run < 64:
            run += 1
        out.append((lvl << 6) | (run - 1))
        i += run
    return bytes(out)


def classify_tf_brackets(alpha_hi: np.ndarray) -> np.ndarray:
    """Return boolean mask of the two diagonal corner brackets via connected components."""
    h, w = alpha_hi.shape
    fg = alpha_hi > 10
    visited = np.zeros((h, w), dtype=bool)
    mask = np.zeros((h, w), dtype=bool)

    for y0 in range(h):
        for x0 in range(w):
            if not fg[y0, x0] or visited[y0, x0]:
                continue
            q = deque([(y0, x0)])
            visited[y0, x0] = True
            pts = []
            xmin = xmax = x0
            ymin = ymax = y0
            while q:
                y, x = q.popleft()
                pts.append((y, x))
                if x < xmin:
                    xmin = x
                if x > xmax:
                    xmax = x
                if y < ymin:
                    ymin = y
                if y > ymax:
                    ymax = y
                for dy, dx in ((-1, 0), (1, 0), (0, -1), (0, 1)):
                    ny, nx = y + dy, x + dx
                    if 0 <= ny < h and 0 <= nx < w and fg[ny, nx] and not visited[ny, nx]:
                        visited[ny, nx] = True
                        q.append((ny, nx))
            # Corner brackets are the only components touching the extreme left/right outer edges
            touches_tl = (xmin <= 2 and ymin <= 2)
            touches_br = (xmax >= w - 3 and ymax >= h - 3)
            if touches_tl or touches_br:
                for py, px in pts:
                    mask[py, px] = True
    return mask


def encode_tagged_2bpp_rle(lvls: np.ndarray, tags: np.ndarray) -> bytes:
    """Encode byte = [tag:1][lvl:2][count-1:5], where lvl==0 always forces tag=0."""
    flat_l = lvls.flatten()
    flat_t = tags.flatten()
    out = bytearray()
    i = 0
    n = len(flat_l)
    while i < n:
        lvl = int(flat_l[i]) & 0x03
        tag = 0 if lvl == 0 else (int(flat_t[i]) & 0x01)
        run = 1
        while i + run < n and run < 32:
            nl = int(flat_l[i + run]) & 0x03
            nt = 0 if nl == 0 else (int(flat_t[i + run]) & 0x01)
            if nl != lvl or nt != tag:
                break
            run += 1
        out.append((tag << 7) | (lvl << 5) | (run - 1))
        i += run
    return bytes(out)


def fmt_c_array(name: str, data: bytes) -> str:
    lines = [f"static const uint8_t {name}[{len(data)}] = {{"]
    for i in range(0, len(data), 16):
        chunk = ", ".join(f"0x{b:02X}" for b in data[i : i + 16])
        lines.append(f"  {chunk},")
    lines.append("};")
    return "\n".join(lines)


def main() -> None:
    ap = argparse.ArgumentParser(description="Generate RLE boot logo C sources.")
    ap.add_argument("--ff", required=True, help="Path to FutureFlow logo PNG (white-on-transparent)")
    ap.add_argument("--tf", required=True, help="Path to secondary logo PNG (black-on-transparent)")
    ap.add_argument("--preview-dir", default="", help="Optional output directory for preview PNG")
    args = ap.parse_args()

    # --- FUTURE FLOW ---
    ff_img = Image.open(args.ff).convert("RGBA")
    ff_bands = split_row_bands(np.array(ff_img)[:, :, 3])
    if len(ff_bands) < 2:
        raise RuntimeError(f"Expected >= 2 row bands in FUTURE FLOW logo, got {ff_bands}")
    mark_y0, mark_y1 = ff_bands[0]
    word_y0, word_y1 = ff_bands[-1]

    ff_mark = ff_img.crop((0, mark_y0, ff_img.width, mark_y1)).resize((FF_W, FF_MARK_H), Image.LANCZOS)
    ff_word = ff_img.crop((0, word_y0, ff_img.width, word_y1)).resize((FF_W, FF_WORD_H), Image.LANCZOS)
    ff_mark_lvl = to_2bpp(np.array(ff_mark)[:, :, 3])
    ff_word_lvl = to_2bpp(np.array(ff_word)[:, :, 3])
    ff_mark_rle = encode_2bpp_rle(ff_mark_lvl)
    ff_word_rle = encode_2bpp_rle(ff_word_lvl)

    # --- TEROR FOX (4.0-Tec) ---
    tf_img = crop_alpha(Image.open(args.tf).convert("RGBA"))
    tf_h = round(TF_W * tf_img.height / tf_img.width)
    tf_alpha_hi = np.array(tf_img)[:, :, 3]
    brk_mask_hi = classify_tf_brackets(tf_alpha_hi)

    # Resize text and brackets separately so anti-aliasing never bleeds across colors
    txt_alpha_hi = np.where(brk_mask_hi, 0, tf_alpha_hi).astype(np.uint8)
    brk_alpha_hi = np.where(brk_mask_hi, tf_alpha_hi, 0).astype(np.uint8)

    txt_res = np.array(Image.fromarray(txt_alpha_hi).resize((TF_W, tf_h), Image.LANCZOS))
    brk_res = np.array(Image.fromarray(brk_alpha_hi).resize((TF_W, tf_h), Image.LANCZOS))

    tf_tag = (brk_res > txt_res).astype(np.uint8)
    tf_alpha = np.maximum(txt_res, brk_res)
    tf_lvl = to_2bpp(tf_alpha)
    tf_rle = encode_tagged_2bpp_rle(tf_lvl, tf_tag)

    # Optional visual preview check
    if args.preview_dir:
        os.makedirs(args.preview_dir, exist_ok=True)
        prev = Image.new("RGB", (320, 172), (0, 0, 0))
        px = prev.load()
        ox, oy = (320 - TF_W) // 2, 20
        for y in range(tf_h):
            for x in range(TF_W):
                l = int(tf_lvl[y, x])
                if l == 0:
                    continue
                fg = (0, 190, 255) if tf_tag[y, x] else (255, 255, 255)
                px[ox + x, oy + y] = tuple(int(round(c * l / 3.0)) for c in fg)
        prev.resize((640, 344), Image.NEAREST).save(os.path.join(args.preview_dir, "tf_connected.png"))

    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    h_path = os.path.join(root, "App", "Inc", "ui_boot_logos.h")
    c_path = os.path.join(root, "App", "Src", "ui_boot_logos.c")

    with open(h_path, "w", encoding="utf-8", newline="\n") as fh:
        fh.write(
            "/**\n"
            " * @file ui_boot_logos.h\n"
            " * @brief RLE-compressed boot logo assets and splash animation entry point.\n"
            " */\n"
            "#ifndef UI_BOOT_LOGOS_H\n"
            "#define UI_BOOT_LOGOS_H\n\n"
            "#include <stdint.h>\n\n"
            f"#define BOOT_FF_MARK_W {FF_W}U\n"
            f"#define BOOT_FF_MARK_H {FF_MARK_H}U\n"
            f"#define BOOT_FF_WORD_W {FF_W}U\n"
            f"#define BOOT_FF_WORD_H {FF_WORD_H}U\n"
            f"#define BOOT_TF_LOGO_W {TF_W}U\n"
            f"#define BOOT_TF_LOGO_H {tf_h}U\n\n"
            "extern const uint8_t g_boot_ff_mark_rle[];\n"
            "extern const uint32_t g_boot_ff_mark_rle_len;\n"
            "extern const uint8_t g_boot_ff_word_rle[];\n"
            "extern const uint32_t g_boot_ff_word_rle_len;\n"
            "extern const uint8_t g_boot_tf_logo_rle[];\n"
            "extern const uint32_t g_boot_tf_logo_rle_len;\n\n"
            "void ui_boot_play(uint8_t target_bl_pct, uint8_t (*read_keys)(void));\n\n"
            "#endif /* UI_BOOT_LOGOS_H */\n"
        )

    with open(c_path, "w", encoding="utf-8", newline="\n") as fc:
        fc.write(
            "/* Auto-generated by firmware/tools/gen_logos.py — do not edit manually. */\n"
            '#include "ui_boot_logos.h"\n\n'
        )
        fc.write(fmt_c_array("g_boot_ff_mark_rle", ff_mark_rle).replace("static ", "") + "\n")
        fc.write(f"const uint32_t g_boot_ff_mark_rle_len = {len(ff_mark_rle)}U;\n\n")
        fc.write(fmt_c_array("g_boot_ff_word_rle", ff_word_rle).replace("static ", "") + "\n")
        fc.write(f"const uint32_t g_boot_ff_word_rle_len = {len(ff_word_rle)}U;\n\n")
        fc.write(fmt_c_array("g_boot_tf_logo_rle", tf_rle).replace("static ", "") + "\n")
        fc.write(f"const uint32_t g_boot_tf_logo_rle_len = {len(tf_rle)}U;\n")

    total = len(ff_mark_rle) + len(ff_word_rle) + len(tf_rle)
    print(
        f"Generated ui_boot_logos.c/.h: "
        f"ff_mark={len(ff_mark_rle)}B ({FF_W}x{FF_MARK_H}), "
        f"ff_word={len(ff_word_rle)}B ({FF_W}x{FF_WORD_H}), "
        f"tf_logo={len(tf_rle)}B ({TF_W}x{tf_h}), "
        f"total={total}B"
    )


if __name__ == "__main__":
    main()
