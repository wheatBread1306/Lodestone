"""Builds lodestone.ttf from lodestone.svg, one glyph (A, B, C) per face. Run after editing the SVG.

    python Source/GUI/Logo/make_font.py         (needs fontTools)

"""
import pathlib
import xml.etree.ElementTree as ET

from fontTools.fontBuilder import FontBuilder
from fontTools.pens.ttGlyphPen import TTGlyphPen

HERE = pathlib.Path(__file__).resolve().parent
EM, VIEW = 960, 48


def main():
    faces = [[tuple(map(float, p.split(","))) for p in e.get("points").split()]
             for e in ET.parse(HERE / "lodestone.svg").getroot().iter("{http://www.w3.org/2000/svg}polygon")]
    names = [chr(ord("A") + i) for i in range(len(faces))]
    glyphs = {".notdef": TTGlyphPen(None).glyph()}
    for name, points in zip(names, faces):
        pen = TTGlyphPen(None)
        points = [(round(x * EM / VIEW), round((VIEW - y) * EM / VIEW)) for x, y in points]
        pen.moveTo(points[0])
        for p in points[1:]:
            pen.lineTo(p)
        pen.closePath()
        glyphs[name] = pen.glyph()

    font = FontBuilder(EM, isTTF=True)
    font.setupGlyphOrder(list(glyphs))
    font.setupCharacterMap({ord(n): n for n in names})
    font.setupGlyf(glyphs)
    table = font.font["glyf"]
    font.setupHorizontalMetrics({n: (EM, getattr(table[n], "xMin", 0)) for n in glyphs})
    font.setupHorizontalHeader(ascent=EM, descent=0)
    font.setupNameTable({"familyName": "Lodestone Logo", "styleName": "Regular"})
    font.setupOS2(sTypoAscender=EM, sTypoDescender=0, sTypoLineGap=0, usWinAscent=EM, usWinDescent=0)
    font.setupPost()
    font.font["head"].created = font.font["head"].modified = 0      # reproducible output
    font.font.recalcTimestamp = False
    font.save(HERE / "lodestone.ttf")


if __name__ == "__main__":
    main()
