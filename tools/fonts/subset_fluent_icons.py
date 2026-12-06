"""Subsets Fluent UI System Icons (Regular) to the icons imlui maps, for external/fonts.

The upstream font (https://github.com/microsoft/fluentui-system-icons, MIT, fonts/FluentSystemIcons-Regular.ttf and
.json) holds every icon at every size, 2.9 MB, with code points past U+FFFF that ImGui's 16-bit ImWchar can't reach.
imlui ships only the 16, 20 and 24 px variants of the icons its Material -> Fluent table names
(src/imlui/skin/fluent/icon_names.cppm), re-encoded from U+E000 on, with a codepoints file (`<fluent name>_<size> <hex>`
per line) that the Fluent design's icon set (imlui.skin.fluent.design) points imlui.theme.icons at.

    python -I tools/fonts/subset_fluent_icons.py <upstream .ttf> <upstream .json> src/imlui/skin/fluent/icon_names.cppm external/fonts

Needs fontTools (pip install fonttools). Run it after changing the table; it rewrites
external/fonts/FluentSystemIcons-Regular.ttf and FluentSystemIcons-Regular.codepoints.
"""

import json
import pathlib
import re
import sys

from fontTools import subset
from fontTools.ttLib import TTFont

SIZES = (16, 20, 24)
FIRST_CODE = 0xE000


def main(ttf_path, json_path, table_path, out_dir):
    upstream = json.loads(pathlib.Path(json_path).read_text(encoding="utf-8"))
    table = pathlib.Path(table_path).read_text(encoding="utf-8")
    names = sorted({fluent for _, fluent in re.findall(r'\{"([a-z0-9_]+)",\s*"([a-z0-9_]+)"\}', table)})
    if not names:
        sys.exit("no {\"material\", \"fluent\"} pairs found in " + table_path)

    wanted = []  # (fluent name_size, upstream code point)
    for name in names:
        found = False
        for size in SIZES:
            code = upstream.get(f"ic_fluent_{name}_{size}_regular")
            if code is not None:
                wanted.append((f"{name}_{size}", code))
                found = True
        if not found:
            sys.exit(f"'{name}' has no {SIZES} px Regular icon upstream")

    options = subset.Options()
    options.hinting = False
    options.layout_features = []
    options.name_IDs = ["*"]
    options.notdef_outline = True
    font = TTFont(ttf_path)
    subsetter = subset.Subsetter(options)
    subsetter.populate(unicodes=[code for _, code in wanted])
    subsetter.subset(font)

    # Re-encode: one BMP Private Use code point per kept glyph, in the order of `wanted`.
    best = font.getBestCmap()
    mapping = {}
    lines = []
    for i, (key, code) in enumerate(wanted):
        new_code = FIRST_CODE + i
        mapping[new_code] = best[code]
        lines.append(f"{key} {new_code:x}")
    cmap = font["cmap"]
    from fontTools.ttLib.tables._c_m_a_p import cmap_format_4

    table4 = cmap_format_4(4)
    table4.platformID, table4.platEncID, table4.language = 3, 1, 0
    table4.cmap = mapping
    cmap.tables = [table4]

    out = pathlib.Path(out_dir)
    font.save(out / "FluentSystemIcons-Regular.ttf")
    (out / "FluentSystemIcons-Regular.codepoints").write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")
    print(f"{len(names)} icons, {len(wanted)} glyphs")


if __name__ == "__main__":
    if len(sys.argv) != 5:
        sys.exit(__doc__)
    main(*sys.argv[1:])
