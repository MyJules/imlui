"""Makes the Fluent faces' companions for external/fonts: the letters Selawik lacks, from Noto Sans.

Selawik has Latin alone, and its license reserves its name, so it is shipped as it is. Noto Sans (SIL OFL 1.1, no
reserved name) is of the same kind and has Cyrillic, Greek, Vietnamese and the rest of Latin. For each Selawik face this
writes a font of only the characters the face lacks, at the weight whose stems are as thick as the face's once scaled,
and scaled to stand between the face's letter and capital heights. The Fluent skin names them as its faces' companions
(setFaceCompanions(), src/imlui/skin/fluent/linked.cpp).

    python tools/fonts/subset_noto_sans.py <NotoSans[wdth,wght].ttf> external/fonts

The upstream font: https://github.com/google/fonts, ofl/notosans/. Needs fontTools (pip install fonttools).
"""

import pathlib
import sys

from fontTools import subset
from fontTools.pens.boundsPen import BoundsPen
from fontTools.ttLib import TTFont
from fontTools.ttLib.scaleUpem import scale_upem
from fontTools.varLib import instancer

FACES = {"Selawik-Regular.ttf": "NotoSans-Regular.ttf", "Selawik-Semibold.ttf": "NotoSans-Semibold.ttf"}
# Latin (with the letter apostrophes and the African letters), accents, Greek, Cyrillic, Vietnamese (in Latin Extended
# Additional), punctuation, currency signs, letterlike symbols.
RANGES = ((0x00A0, 0x036F), (0x0370, 0x03FF), (0x0400, 0x052F), (0x1E00, 0x1EFF), (0x2000, 0x206F),
          (0x20A0, 0x20CF), (0x2100, 0x214F))


def bounds(font, char):
    glyphs = font.getGlyphSet()
    pen = BoundsPen(glyphs)
    glyphs[font.getBestCmap()[ord(char)]].draw(pen)
    return pen.bounds


def stem(font):
    """The thickness of an `l`, in em."""
    box = bounds(font, "l")
    return (box[2] - box[0]) / font["head"].unitsPerEm


def heights(font):
    """Of an `x` and an `H`, in em."""
    return [bounds(font, c)[3] / font["head"].unitsPerEm for c in "xH"]


def companion(upstream, face, axes, ranges, replace=False):
    """Of the variable font `upstream`, with its other axes at `axes`: the characters in `ranges` that `face` lacks, or
    with `replace` all of them."""
    def at_weight(weight):
        return instancer.instantiateVariableFont(TTFont(upstream), {"wght": weight, **axes}, inplace=True)

    source = at_weight(400)
    scale = sum(f / s for f, s in zip(heights(face), heights(source))) / 2
    low, high = 300.0, 800.0
    while high - low > 1:  # the stem grows with the weight
        middle = (low + high) / 2
        if stem(at_weight(middle)) * scale < stem(face):
            low = middle
        else:
            high = middle
    weight = round(low)
    font = at_weight(weight)

    has = set() if replace else set(face.getBestCmap())
    wanted = [c for c in font.getBestCmap() if c not in has and any(a <= c <= b for a, b in ranges)]
    options = subset.Options()
    options.hinting = False  # stb_truetype reads none
    options.layout_features = []
    options.drop_tables += ["GDEF", "GPOS", "GSUB", "STAT", "MVAR", "gasp"]
    options.name_IDs = [0, 1, 2, 4, 5, 6, 13, 14]
    options.notdef_outline = True
    cut = subset.Subsetter(options)
    cut.populate(unicodes=wanted)
    cut.subset(font)

    # Scaled: the outlines by `scale`, the em as it was.
    em = font["head"].unitsPerEm
    scale_upem(font, round(em * scale))
    font["head"].unitsPerEm = em
    font["OS/2"].usWeightClass = weight
    return font, scale, weight, len(wanted)


def main(upstream, out_dir):
    out = pathlib.Path(out_dir)
    for face_name, name in FACES.items():
        font, scale, weight, count = companion(upstream, TTFont(out / face_name), {"wdth": 100}, RANGES)
        font.save(out / name)
        print(f"{name}: {count} characters, weight {weight}, scaled {scale:.3f}, {(out / name).stat().st_size} bytes")


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    main(*sys.argv[1:])
