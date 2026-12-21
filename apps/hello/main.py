# Hello -- the App Library's example app. Copy this folder to start your own.
import haven

name = (haven.read("name.txt") or b"").decode()
focus = not name          # the cursor starts in the box the first time
dark = False
clicks = 0

while haven.frame():
    w, h = haven.size()
    t = haven.theme()
    haven.clear()
    haven.text(24, 24, "Hello" + (", " + name if name else "") + "!", size=t["size"] * 2, bold=True)
    haven.text(24, 24 + haven.line_h(t["size"] * 2) + 8, "This window is a Python app from the App Library.", color=t["muted"])

    if haven.key() == haven.KEY_TAB:
        focus = not focus
    y = 120
    haven.text(24, y, "Your name")
    name, focus, entered = haven.textfield(24, y + 28, min(360, w - 48), 36, name, focus, "Type it here")
    if haven.button(24, y + 76, 120, 36, "Save", True) or entered:
        haven.write("name.txt", name.encode())
        haven.toast("Saved, " + name, "success")
        focus = not name          # the cursor starts in the box the first time

    y += 140
    if haven.button(24, y, 160, 36, "Click me"):
        clicks += 1
    haven.text(200, y + 8, "Clicked %d time%s" % (clicks, "" if clicks == 1 else "s"))

    y += 56
    dark = haven.toggle(24, y, 260, 32, "A dark box below", dark)
    haven.panel(24, y + 44, min(360, w - 48), 60, 0x202020 if dark else t["panel"])
    haven.text(40, y + 62, "Copy me", color=0xFFFFFF if dark else t["text"], bg=0x202020 if dark else t["panel"])
    if haven.button(min(360, w - 48) - 76, y + 56, 76, 36, "Copy"):
        haven.copy("Hello from HavenDOS!")
        haven.toast("Copied")
    haven.present()
