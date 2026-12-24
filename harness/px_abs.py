"""px_abs.py -- the guest's desktop and the pointer for harnesses of
v0.9.20.4 and later. The pictured sign-in of 0.9.19 left windows_099's
sign_in() behind, and QEMU's pointer is absolute now (vmmouse), so
px_mouse.to(), which walks with relative moves, goes nowhere."""
import time

import apps_0920 as AP
import windows_099 as W9
from mouse_apps import ev


def desk(q, cols=128, rows=50, lines=()):
    """The demo desktop at cols x rows with the network up and `lines`
    typed in the Terminal, which stays open behind."""
    AP.demo_desktop(q); W9.open_app(q, "terminal", settle=2.5)
    q.line("resolution %dx%d" % (cols, rows), settle=0.05, pause=1.5)
    q.key("ret"); time.sleep(0.5); q.set_grid(cols, rows)
    q.line("ifconfig dhcp", settle=0.05, pause=3)
    for l in lines:
        q.line(l, settle=0.05, pause=0.3)


def to(q, x, y):
    """The pointer to screen pixel (x, y) at 1280x800, where the desktop is
    the 1024 pixels in the middle."""
    ev(q, [{"type": "abs", "data": {"axis": "x", "value": int((x - 128) / 0.8 * 32767 / 1280)}},
           {"type": "abs", "data": {"axis": "y", "value": int(y * 32767 / 800)}}])
    time.sleep(0.2)
