"""Makes the bundled faces' arrows for external/fonts, from Inter.

Selawik has no arrows and Roboto two, up and down, half as wide as Inter's; upstream Noto Sans has none. Inter (SIL OFL
1.1, no reserved name) draws the common ones. For each face this writes a font of Inter's arrows alone, all of them, so
that they match each other (in Roboto's place too: FaceCompanion's `replacesFrom`), at the weight whose stems are as
thick as the face's once scaled, and scaled to the face's letter and capital heights (subset_noto_sans.py, which does
the work). The skins name them among their faces' companions (setFaceCompanions(), linked.cpp in
src/imlui/skin/material and fluent).

    python tools/fonts/subset_inter_arrows.py <Inter[opsz,wght].ttf> external/fonts

The upstream font: https://github.com/google/fonts, ofl/inter/. Needs fontTools (pip install fonttools).
"""

import pathlib
import sys

from fontTools.ttLib import TTFont

from subset_noto_sans import companion

FACES = ("Roboto-Regular", "Roboto-Medium", "Selawik-Regular", "Selawik-Semibold")
ARROWS = ((0x2190, 0x21FF),)


def main(upstream, out_dir):
    out = pathlib.Path(out_dir)
    for face in FACES:
        # opsz 14: Inter's design for text, not for headlines.
        font, scale, weight, count = companion(upstream, TTFont(out / f"{face}.ttf"), {"opsz": 14}, ARROWS,
                                               replace=True)
        name = f"Inter-Arrows-{face}.ttf"
        font.save(out / name)
        print(f"{name}: {count} characters, weight {weight}, scaled {scale:.3f}, {(out / name).stat().st_size} bytes")


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    main(*sys.argv[1:])
