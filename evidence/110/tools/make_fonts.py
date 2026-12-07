# Generates N small font families (Regular + Bold) with distinct family names.
import sys
from fontTools.ttLib import TTFont
from fontTools import subset

src_regular, src_bold, out_dir, count = sys.argv[1], sys.argv[2], sys.argv[3], int(sys.argv[4])

def small(path):
    opts = subset.Options()
    font = TTFont(path)
    sub = subset.Subsetter(opts)
    sub.populate(text="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789 ")
    sub.subset(font)
    return font

for style, src in (("Regular", src_regular), ("Bold", src_bold)):
    base = small(src)
    base.save(f"{out_dir}/base-{style}.ttf")
    for i in range(count):
        font = TTFont(f"{out_dir}/base-{style}.ttf")
        family = f"Generated Family {i:04d}"
        name = font["name"]
        for rec in list(name.names):
            if rec.nameID in (1, 16):
                rec.string = family
            elif rec.nameID == 4:
                rec.string = f"{family} {style}"
            elif rec.nameID == 6:
                rec.string = f"GeneratedFamily{i:04d}-{style}"
            elif rec.nameID in (2, 17):
                rec.string = style
        font.save(f"{out_dir}/gen{i:04d}-{style}.ttf")
