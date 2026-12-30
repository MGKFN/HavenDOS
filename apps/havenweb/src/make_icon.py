"""Generate the Haven Browser application icon. Requires Pillow."""
from pathlib import Path
from PIL import Image, ImageDraw

S = 4
im = Image.new("RGBA", (256*S, 256*S))
mask = Image.new("L", im.size)
d = ImageDraw.Draw(mask)
d.rounded_rectangle((14*S, 14*S, 242*S, 242*S), radius=49*S, fill=255)
d = ImageDraw.Draw(im)
for y in range(256*S):
    t = y / (256*S-1)
    d.line((0, y, 256*S, y), fill=(int(34-19*t), int(105-65*t), int(150-64*t), 255))
im.putalpha(mask)
d = ImageDraw.Draw(im)
def pts(points):
    return [(int(x*S), int(y*S)) for x, y in points]
shield = [(128,42),(197,68),(192,132),(175,169),(150,194),(128,209),
          (106,194),(81,169),(64,132),(59,68),(128,42)]
d.line(pts(shield), fill=(216,248,255,255), width=7*S, joint="curve")
d.ellipse((90*S,82*S,166*S,158*S), outline=(255,255,255,255), width=5*S)
d.ellipse((112*S,82*S,144*S,158*S), outline=(255,255,255,255), width=4*S)
d.line(pts([(91,120),(165,120)]), fill=(255,255,255,255), width=4*S)
im.resize((256,256),Image.Resampling.LANCZOS).save(Path(__file__).resolve().parents[1]/"icon.png")
