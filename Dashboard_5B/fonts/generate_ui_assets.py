"""Makes montserrat_big.h (digits of 56 and 72 px) and ui_icons.h (the drawn symbols).

    python generate_ui_assets.py <Montserrat-Medium.ttf> <browser.exe>

The font is the one that LVGL brings along (SIL Open Font License). A browser without a window
does the drawing, so that no other package is needed. This script is for development; only the
two generated headers are compiled.
"""

from pathlib import Path
import base64
import json
import re
import subprocess
import sys
import tempfile

# Our own drawings, in a box of 48 x 48. Class f: filled, the rest only as lines.
ICONS = {
    "engine": '<path d="M8 20h5l4-5h14l3 4h5v5h3v-4h3v16h-3v-4h-3v6H19l-5-5H8v5H5V18h3z"/><path d="M17 15v-4M30 15v-4M13 11h21"/>',
    "dpf": '<rect x="10" y="12" width="28" height="24" rx="5"/><path d="M2 24h8M38 24h8"/><g class="f"><circle cx="18" cy="19" r="2"/><circle cx="25" cy="23" r="2"/><circle cx="31" cy="18" r="2"/><circle cx="18" cy="28" r="2"/><circle cx="31" cy="29" r="2"/><circle cx="24" cy="31" r="2"/></g>',
    "regen": '<path d="M24 5c3 7 11 10 11 21a11 11 0 0 1-22 0c0-5 3-7 4-11 2 2 3 4 3 6 3-4 5-9 4-16z"/><path d="M24 27c2 3 4 4 4 7a4 4 0 0 1-8 0c0-3 3-4 4-7z"/>',
    "water": '<path d="M22 27V7h5v20M27 11h6M27 17h6M27 23h6"/><circle class="f" cx="24.5" cy="30" r="5"/><path d="M5 34c3-3 6-3 8 0M36 34c3-3 6-3 8 0M5 42c4-3 7-3 10 0s7 3 10 0 7-3 10 0 6 2 8 0"/>',
    "egt": '<path d="M18 28V10a4 4 0 0 1 8 0v18a8 8 0 1 1-8 0z"/><circle class="f" cx="22" cy="34" r="4"/><path d="M22 34V18M33 10c4 3-4 6 0 9s-4 6 0 9M41 10c4 3-4 6 0 9s-4 6 0 9"/>',
    "battery": '<rect x="5" y="15" width="38" height="24" rx="3"/><path d="M11 15v-5h7v5M30 15v-5h7v5M11 27h8M29 27h8M33 23v8"/>',
    "card": '<path d="M12 6h17l8 8v28H12zM18 6v9M23 6v9M28 8v7"/><path d="M24 22v9M24 35v1"/>',
    "trip": '<circle cx="11" cy="37" r="5"/><circle cx="37" cy="11" r="5"/><path d="M16 37h14a7 7 0 0 0 0-14H18a6 6 0 0 1 0-12h14"/>',
    "settings": '<path d="M6 13h18M34 13h8M6 24h6M22 24h20M6 35h22M38 35h4"/><circle cx="29" cy="13" r="5"/><circle cx="17" cy="24" r="5"/><circle cx="33" cy="35" r="5"/>',
    "listen": '<path d="M6 24h5l4-11 7 24 7-30 6 24 3-7h4"/>',
    "board": '<rect x="12" y="12" width="24" height="24" rx="3"/><path d="M18 12V5M30 12V5M18 43v-7M30 43v-7M12 18H5M12 30H5M43 18h-7M43 30h-7"/>',
    "light": '<circle cx="24" cy="24" r="8"/><path d="M24 5v6M24 37v6M5 24h6M37 24h6M11 11l4 4M33 33l4 4M37 11l-4 4M15 33l-4 4"/>',
    "clock": '<circle cx="24" cy="24" r="18"/><path d="M24 13v11l8 6"/>',
    "gauge": '<rect x="5" y="9" width="38" height="30" rx="4"/><path d="M14 18v12M34 18v12M20 28a5 5 0 1 1 8 0"/>',
}
# name, size
WANTED = [(name, 52) for name in ("engine", "dpf", "regen", "water", "egt", "battery", "card")]
WANTED += [(name, 72) for name in ("regen", "card", "listen", "settings", "trip", "board")]
WANTED += [("gauge", 48), ("board", 48), ("clock", 48), ("light", 44)]
CHARS = "-.0123456789:<h"
SIZES = {56: 1.5, 72: 2.0}  # px: how much bolder

PAGE = """<meta charset=utf-8><style>@font-face{font-family:M;src:url(data:font/ttf;base64,%s)}</style><pre id=o></pre><script>
const ICONS=%s,WANTED=%s,CHARS=%s,SIZES=%s,out={icons:[],fonts:[]};
const hex=a=>Array.from(a,v=>v.toString(16).padStart(2,'0')).join('');
function alpha(c,w,h){const d=c.getImageData(0,0,w,h).data,a=new Uint8Array(w*h);for(let i=0;i<a.length;i++)a[i]=d[4*i+3];return a}
function canvas(w,h){const e=document.createElement('canvas');e.width=w;e.height=h;return e.getContext('2d',{willReadFrequently:true})}
(async()=>{await document.fonts.load('56px M');
for(const [n,s] of WANTED){const i=new Image();i.src='data:image/svg+xml;utf8,'+encodeURIComponent(`<svg xmlns="http://www.w3.org/2000/svg" width="${s}" height="${s}" viewBox="0 0 48 48"><style>.f{fill:#000}</style><g fill="none" stroke="#000" stroke-width="3" stroke-linejoin="round" stroke-linecap="round">${ICONS[n]}</g></svg>`);await i.decode();const c=canvas(s,s);c.drawImage(i,0,0);out.icons.push([n,s,hex(alpha(c,s,s))])}
for(const s in SIZES){const g=[];for(const ch of CHARS){const W=2*s,H=2*s,bx=s/2|0,by=3*s/2|0,c=canvas(W,H);c.font=s+'px M';c.lineWidth=SIZES[s];c.lineJoin='round';c.fillText(ch,bx,by);c.strokeText(ch,bx,by);
const a=alpha(c,W,H).map(v=>Math.round(v/17));let x0=W,x1=-1,y0=H,y1=-1;for(let y=0;y<H;y++)for(let x=0;x<W;x++)if(a[y*W+x]){x0=Math.min(x0,x);x1=Math.max(x1,x);y0=Math.min(y0,y);y1=Math.max(y1,y)}
const n=[];for(let y=y0;y<=y1;y++)for(let x=x0;x<=x1;x++)n.push(a[y*W+x]);g.push([ch.charCodeAt(0),Math.round(16*(c.measureText(ch).width+SIZES[s]*.6)),x1-x0+1,y1-y0+1,x0-bx,by-1-y1,n.map(v=>v.toString(16)).join('')])}out.fonts.push([+s,g])}
document.getElementById('o').textContent=JSON.stringify(out)})()</script>"""


def rows(data):
    return ["    " + ", ".join(f"0x{value:02x}" for value in data[i:i + 24]) + "," for i in range(0, len(data), 24)]


def main():
    font, browser = sys.argv[1:3]
    folder = Path(__file__).resolve().parent
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as temporary:
        page = Path(temporary) / "assets.html"
        page.write_text(PAGE % (base64.b64encode(Path(font).read_bytes()).decode(), json.dumps(ICONS), json.dumps(WANTED),
                                json.dumps(CHARS), json.dumps(SIZES)), encoding="utf-8")
        answer = subprocess.run([browser, "--headless=new", "--disable-gpu", f"--user-data-dir={temporary}/profile",
                                 "--virtual-time-budget=10000", "--dump-dom", page.as_uri()], capture_output=True, timeout=90)
    text = answer.stdout.decode("utf-8")
    made = json.loads(re.search(r'<pre id="o">(\{.*?\})</pre>', text, re.S).group(1).replace("&lt;", "<"))

    icons = ["/* Generated by generate_ui_assets.py. Our own drawings, as transparency; the page gives the colour. */",
             "#pragma once", "#include <lvgl.h>"]
    for name, size, data in made["icons"]:
        label = f"icon_{name}_{size}"
        icons += [f"static LV_ATTRIBUTE_LARGE_CONST const uint8_t {label}_map[] = {{", *rows(bytes.fromhex(data)), "};",
                  f"static const lv_img_dsc_t {label} = {{",
                  f"    .header = {{.cf = LV_IMG_CF_ALPHA_8BIT, .always_zero = 0, .reserved = 0, .w = {size}, .h = {size}}},",
                  f"    .data_size = sizeof({label}_map), .data = {label}_map,", "};"]
    (folder / "ui_icons.h").write_text("\n".join(icons) + "\n", encoding="utf-8", newline="\n")

    fonts = [f'/* Generated by generate_ui_assets.py from Montserrat Medium (SIL Open Font License). Only "{CHARS}". */',
             "#pragma once", "#include <lvgl.h>"]
    for size, glyphs in made["fonts"]:
        bitmap, descriptions = bytearray(), []
        for _, advance, width, height, x, y, nibbles in glyphs:
            descriptions.append((len(bitmap), advance, width, height, x, y))
            nibbles += "0" * (len(nibbles) % 2)
            bitmap += bytes.fromhex(nibbles)
        first = glyphs[0][0]
        name = f"montserrat_big_{size}"
        # Only the height of the digits: the titles sit close above them.
        top = max(d[3] + d[5] for d in descriptions)
        base = max(0, -min(d[5] for d in descriptions))
        fonts += [f"static LV_ATTRIBUTE_LARGE_CONST const uint8_t {name}_bitmap[] = {{", *rows(bitmap), "};",
                  f"static const lv_font_fmt_txt_glyph_dsc_t {name}_glyphs[] = {{",
                  "    {.bitmap_index = 0, .adv_w = 0, .box_w = 0, .box_h = 0, .ofs_x = 0, .ofs_y = 0},",
                  *[f"    {{.bitmap_index = {d[0]}, .adv_w = {d[1]}, .box_w = {d[2]}, .box_h = {d[3]}, .ofs_x = {d[4]}, .ofs_y = {d[5]}}}," for d in descriptions],
                  "};", f"static const uint16_t {name}_chars[] = {{{', '.join(str(g[0] - first) for g in glyphs)}}};",
                  f"static const lv_font_fmt_txt_cmap_t {name}_cmaps[] = {{",
                  f"    {{.range_start = {first}, .range_length = {glyphs[-1][0] - first + 1}, .glyph_id_start = 1,",
                  f"     .unicode_list = {name}_chars, .glyph_id_ofs_list = NULL, .list_length = {len(glyphs)},",
                  "     .type = LV_FONT_FMT_TXT_CMAP_SPARSE_TINY},", "};",
                  f"static lv_font_fmt_txt_glyph_cache_t {name}_cache;",
                  f"static const lv_font_fmt_txt_dsc_t {name}_dsc = {{",
                  f"    .glyph_bitmap = {name}_bitmap, .glyph_dsc = {name}_glyphs, .cmaps = {name}_cmaps, .kern_dsc = NULL,",
                  "    .kern_scale = 0, .cmap_num = 1, .bpp = 4, .kern_classes = 0, .bitmap_format = 0,",
                  f"    .cache = &{name}_cache,", "};",
                  f"static const lv_font_t {name} = {{",
                  "    .get_glyph_dsc = lv_font_get_glyph_dsc_fmt_txt, .get_glyph_bitmap = lv_font_get_bitmap_fmt_txt,",
                  f"    .line_height = {top + base}, .base_line = {base}, .subpx = LV_FONT_SUBPX_NONE,",
                  "    .underline_position = -5, .underline_thickness = 3,",
                  f"    .dsc = &{name}_dsc, .fallback = &lv_font_montserrat_48, .user_data = NULL,", "};"]
        print(size, "px:", len(glyphs), "characters,", len(bitmap), "bytes, line height", top + base)
    (folder / "montserrat_big.h").write_text("\n".join(fonts) + "\n", encoding="utf-8", newline="\n")
    print(len(made["icons"]), "symbols,", sum(s * s for _, s, _ in made["icons"]), "bytes")


main()
