"""Original background art and icons for the installers (no game artwork)."""
from PIL import Image, ImageDraw, ImageFilter
import random

W, H = 1024, 576


def save(img, name):
    img = img.convert("RGB")
    img.save(name + ".png")
    open(name + ".rgb", "wb").write(img.tobytes())


# ---------- SMB3-style: sky, clouds, hills, brick ground (generic shapes)
bg = Image.new("RGBA", (W, H))
d = ImageDraw.Draw(bg)
for y in range(H):
    t = y / H
    d.line([(0, y), (W, y)], fill=(int(92 + 70 * t), int(148 + 70 * t), int(252 - 30 * t), 255))
cl = Image.new("RGBA", (W, H), (0, 0, 0, 0))
cd = ImageDraw.Draw(cl)
for cx, cy, s in ((140, 110, 1.0), (520, 70, 0.8), (860, 150, 1.1), (330, 230, 0.6)):
    for dx, dy, rr in ((-50, 10, 40), (0, -10, 55), (55, 8, 42), (20, 20, 45)):
        cd.ellipse([cx + dx * s - rr * s, cy + dy * s - rr * s, cx + dx * s + rr * s, cy + dy * s + rr * s],
                   fill=(255, 255, 255, 235))
bg = Image.alpha_composite(bg, cl.filter(ImageFilter.GaussianBlur(1)))
hills = Image.new("RGBA", (W, H), (0, 0, 0, 0))
hd = ImageDraw.Draw(hills)
for cx, rr, col in ((150, 230, (60, 170, 80)), (470, 170, (80, 190, 90)), (820, 260, (56, 160, 74))):
    hd.ellipse([cx - rr, H - 150 - rr * 0.8, cx + rr, H - 150 + rr * 0.8], fill=col + (255,))
    hd.ellipse([cx - rr * 0.25, H - 150 - rr * 0.62, cx + rr * 0.05, H - 150 - rr * 0.5], fill=(255, 255, 255, 90))
bg = Image.alpha_composite(bg, hills)
d = ImageDraw.Draw(bg)
gy = H - 120
d.rectangle([0, gy, W, H], fill=(200, 100, 44, 255))
for row in range(0, 130, 30):
    yy = gy + row
    d.line([(0, yy), (W, yy)], fill=(96, 44, 18, 255), width=4)
    off = 0 if (row // 30) % 2 == 0 else 30
    for x in range(-off, W, 60):
        d.line([(x, yy), (x, yy + 30)], fill=(96, 44, 18, 255), width=4)
d.rectangle([0, gy - 12, W, gy + 2], fill=(70, 180, 60, 255))
save(bg, "smb3_bg")

im = Image.open("../../res/icon_1024.png").convert("RGBA").resize((112, 112), Image.LANCZOS)
open("smb3_icon112.rgba", "wb").write(im.tobytes())
