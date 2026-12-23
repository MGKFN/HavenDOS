#!/usr/bin/env python3
"""gl_compare.py -- HavenDOS's own 3D beside Mesa's OpenGL (v0.9.20.2).

    python3 tools/gl_compare.py [out dir]        needs gcc, libosmesa6-dev, pillow, numpy

Draws the scenes of tests/gl_scenes.inc with both, writes own-, mesa- and
diff- pictures and one sheet of all, and says how many pixels are clearly
different (more than 24 of 255 in a channel). Edges always are, a little:
the standard leaves a pixel's width to whoever draws. A number that jumps
after a change to kernel/gl.c is what this is for."""
import os
import subprocess
import sys

import numpy as np
from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
LIMIT = 3.0                                   # percent

MESA = r'''
#include "gl_scenes.inc"
#include <stdio.h>
extern void *OSMesaCreateContextExt(GLenum f, GLint d, GLint s, GLint a, void *share);
extern GLboolean OSMesaMakeCurrent(void *c, void *buf, GLenum type, GLsizei w, GLsizei h);
int main(int argc, char **argv)
{
    static unsigned char buf[W*H*4];
    void *c = OSMesaCreateContextExt(GL_RGBA, 24, 8, 0, 0);
    if (argc < 2 || !c || !OSMesaMakeCurrent(c, buf, GL_UNSIGNED_BYTE, W, H)) return 1;
    textures();
    for (int i = 0; i < NSCENES; i++) {
        scene(i); glFinish();
        char f[400]; snprintf(f, sizeof f, "%s/mesa-%s.ppm", argv[1], scenes[i].name);
        FILE *p = fopen(f, "wb"); fprintf(p, "P6 %d %d 255\n", W, H);
        for (int y = H - 1; y >= 0; y--) for (int x = 0; x < W; x++) fwrite(buf + (y*W+x)*4, 1, 3, p);
        fclose(p);
    }
    return 0;
}
'''


def main():
    out = os.path.abspath(sys.argv[1]) if len(sys.argv) > 1 else "/tmp/hd_gl"
    os.makedirs(out, exist_ok=True)
    t, s = os.path.join(ROOT, "tests"), os.path.join(ROOT, "sdk")
    flags = ["-O2", "-std=gnu11", "-Wno-psabi", "-I" + s + "/include", "-I" + t]
    src = os.path.join(out, "mesa.c")
    open(src, "w").write(MESA)
    subprocess.check_call(["gcc", *flags, "-o", out + "/mesa", src, s + "/lib/glu.c", "-lOSMesa", "-lm"])
    subprocess.check_call(["gcc", *flags, "-DGL_HOSTED", "-o", out + "/own", t + "/test_gl.c", s + "/lib/gl.c", s + "/lib/glu.c", ROOT + "/kernel/gl.c", "-lm"])
    subprocess.check_call([out + "/mesa", out])
    subprocess.check_call([out + "/own", out])
    names = sorted(f[4:-4] for f in os.listdir(out) if f.startswith("own-") and f.endswith(".ppm"))
    sheet, bad = None, 0
    for i, n in enumerate(names):
        a = Image.open("%s/own-%s.ppm" % (out, n))
        b = Image.open("%s/mesa-%s.ppm" % (out, n))
        d = np.abs(np.asarray(a, np.int16) - np.asarray(b, np.int16)).max(2)
        p = 100.0 * (d > 24).mean()
        bad += p > LIMIT
        print("%-10s %5.2f %% clearly different, mean %.2f%s" % (n, p, d.mean(), "   <-- look" if p > LIMIT else ""))
        c = Image.fromarray(np.minimum(d * 4, 255).astype(np.uint8)).convert("RGB")
        if sheet is None:
            sheet = Image.new("RGB", (a.width * 3 + 20, (a.height + 10) * len(names)))
        for k, im in enumerate((a, b, c)):
            sheet.paste(im, (k * (a.width + 10), i * (a.height + 10)))
    sheet.save(out + "/sheet.png")
    print("own, Mesa, difference: %s/sheet.png" % out)
    return bad != 0


if __name__ == "__main__":
    sys.exit(main())
