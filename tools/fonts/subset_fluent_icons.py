"""Subsets Fluent UI System Icons (Regular) to the icons imlui bundles, for external/fonts.

The upstream font (https://github.com/microsoft/fluentui-system-icons, MIT, fonts/FluentSystemIcons-Regular.ttf and
.json) holds every icon at every size, 2.9 MB, with code points past U+FFFF that ImGui's 16-bit ImWchar can't reach.
imlui ships only the 16, 20 and 24 px variants of two lists of Fluent names: the icons the Fluent skin draws (the
names in FluentSkin::iconNames(), src/imlui/skin/fluent/fluent_skin.cppm) and the common icons bundled for apps
(tools/fonts/fluent_icons.txt, one name per line), re-encoded from U+E000 on, with a codepoints file
(`<fluent name>_<size> <hex>` per line): the icon pack "fluent" (src/imlui/icons/fluent/linked.cpp) that
imlui.theme.icons loads.

    python -I tools/fonts/subset_fluent_icons.py <upstream .ttf> <upstream .json> \
        src/imlui/skin/fluent/fluent_skin.cppm tools/fonts/fluent_icons.txt external/fonts

Needs fontTools (pip install fonttools). Run it after changing either list; it rewrites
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


def skin_names(skin_path):
    """The string literals of FluentSkin::iconNames()'s body in `skin_path`."""
    source = pathlib.Path(skin_path).read_text(encoding="utf-8")
    start = source.find("FluentSkin::iconNames() const {")
    if start < 0:
        sys.exit("no FluentSkin::iconNames() in " + skin_path)
    body = source[start:source.index("\n}\n", start)]
    return set(re.findall(r'"([a-z0-9_]+)"', body))


def listed_names(list_path):
    """The names in `list_path`, one per line, # comments and blank lines left out."""
    lines = pathlib.Path(list_path).read_text(encoding="utf-8").splitlines()
    return {line.strip() for line in lines if line.strip() and not line.startswith("#")}


def main(ttf_path, json_path, skin_path, list_path, out_dir):
    upstream = json.loads(pathlib.Path(json_path).read_text(encoding="utf-8"))
    from_skin = skin_names(skin_path)
    if not from_skin:
        sys.exit("FluentSkin::iconNames() in " + skin_path + " lists no names")
    names = sorted(from_skin | listed_names(list_path))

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
    if len(sys.argv) != 6:
        sys.exit(__doc__)
    main(*sys.argv[1:])
