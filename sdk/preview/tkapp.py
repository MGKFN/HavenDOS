"""The preview's window (tryapp.py), with Tk."""
import tkinter as tk
from tkinter import messagebox
from PIL import ImageTk

KEYSYM = {"Up": 0x148, "Down": 0x150, "Left": 0x14B, "Right": 0x14D, "Home": 0x147, "End": 0x14F,
          "Delete": 0x153, "Return": 10, "KP_Enter": 10, "BackSpace": 8, "Tab": 9, "Escape": 27}


class Window:
    def __init__(self, state, title):
        self.S = state
        self.root = tk.Tk()
        self.title = title
        self.root.title(title)
        self.root.geometry("%dx%d" % (state.w, state.h))
        self.cv = tk.Label(self.root, bd=0)
        self.cv.pack(fill="both", expand=True)
        self.q = []
        self.gone = False
        self.root.protocol("WM_DELETE_WINDOW", self.close)
        self.root.bind("<Key>", self.on_key)
        self.root.bind("<Motion>", lambda e: self.q.append(("move", e.x, e.y)))
        self.root.bind("<ButtonPress-1>", lambda e: self.q.append(("press", e.x, e.y)))
        self.root.bind("<Double-Button-1>", lambda e: self.q.append(("dbl", e.x, e.y)))
        self.root.bind("<ButtonRelease-1>", lambda e: self.q.append(("release", e.x, e.y)))
        self.root.bind("<ButtonPress-3>", lambda e: self.q.append(("right", e.x, e.y)))
        self.root.bind("<MouseWheel>", lambda e: self.q.append(("wheel", -1 if e.delta > 0 else 1, 0)))
        self.root.bind("<Configure>", self.on_size)

    def close(self):
        self.gone = True

    def on_size(self, e):
        if e.widget is self.root and e.width > 50 and e.height > 50 and (e.width, e.height) != (self.S.w, self.S.h):
            self.S.w, self.S.h = e.width, e.height
            self.q.append(("size", 0, 0))

    def on_key(self, e):
        k = KEYSYM.get(e.keysym, ord(e.char) if len(e.char) == 1 else -1)
        if k >= 0:
            self.q.append(("key", k, 0))

    def poll(self, i, wait):
        import time
        self.root.update()
        while wait and not self.q and not self.gone:
            time.sleep(0.01)
            self.root.update()
        while self.q:
            kind, a, b = self.q.pop(0)
            if kind == "key":
                i.key = a
                break
            if kind == "wheel":
                i.wheel = a
                break
            if kind == "size":
                break
            i.mx, i.my = a, b
            if kind in ("press", "dbl"):
                i.down = i.pressed = True
                i.dbl = kind == "dbl"
                break
            if kind == "release":
                i.down, i.released = False, True
                break
            if kind == "right":
                i.right = True
                break
        return not self.gone

    def show(self, img):
        self.pic = ImageTk.PhotoImage(img)
        self.cv.configure(image=self.pic)
        self.root.update_idletasks()

    def toast(self, m):
        self.root.title(self.title + "  -  " + m)

    def dialog(self, title, message, buttons):
        if len(buttons) == 1:
            messagebox.showinfo(title, message)
            return 0
        return 0 if messagebox.askokcancel(title, "%s\n\nOK = %s" % (message, buttons[0])) else 1

    def menu(self, x, y, items):
        got = tk.IntVar(value=-1)
        m = tk.Menu(self.root, tearoff=0)
        for n, s in enumerate(items):
            m.add_command(label=s, command=lambda n=n: got.set(n))
        m.tk_popup(self.root.winfo_rootx() + x, self.root.winfo_rooty() + y)
        self.root.update()
        return got.get()
