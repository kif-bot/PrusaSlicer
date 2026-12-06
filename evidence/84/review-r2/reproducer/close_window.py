"""Closes the top-level windows whose title contains the given text, as the window manager's close
button does (WM_DELETE_WINDOW). Prints the titles it closed. Needs only libX11.
    close_window.py TEXT"""
import ctypes, ctypes.util, sys

x = ctypes.CDLL(ctypes.util.find_library("X11") or "libX11.so.6")
x.XOpenDisplay.restype = ctypes.c_void_p
x.XOpenDisplay.argtypes = [ctypes.c_char_p]
x.XDefaultRootWindow.restype = ctypes.c_ulong
x.XDefaultRootWindow.argtypes = [ctypes.c_void_p]
x.XInternAtom.restype = ctypes.c_ulong
x.XInternAtom.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_int]
x.XGetWindowProperty.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.c_ulong, ctypes.c_long,
    ctypes.c_long, ctypes.c_int, ctypes.c_ulong, ctypes.POINTER(ctypes.c_ulong),
    ctypes.POINTER(ctypes.c_int), ctypes.POINTER(ctypes.c_ulong), ctypes.POINTER(ctypes.c_ulong),
    ctypes.POINTER(ctypes.c_void_p)]
x.XSendEvent.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.c_int, ctypes.c_long, ctypes.c_void_p]
x.XFlush.argtypes = [ctypes.c_void_p]

dpy = x.XOpenDisplay(None)
if not dpy:
    sys.exit("no display")
root = x.XDefaultRootWindow(dpy)

def prop(win, name, type_name):
    atype, fmt, n, after, data = ctypes.c_ulong(), ctypes.c_int(), ctypes.c_ulong(), ctypes.c_ulong(), ctypes.c_void_p()
    if x.XGetWindowProperty(dpy, win, x.XInternAtom(dpy, name, 0), 0, 1 << 20, 0,
                            x.XInternAtom(dpy, type_name, 0), ctypes.byref(atype), ctypes.byref(fmt),
                            ctypes.byref(n), ctypes.byref(after), ctypes.byref(data)) != 0 or not data:
        return None
    if fmt.value == 8:
        return ctypes.string_at(data, n.value)
    return [ctypes.cast(data, ctypes.POINTER(ctypes.c_ulong))[i] for i in range(n.value)]

class ClientMessage(ctypes.Structure):
    _fields_ = [("type", ctypes.c_int), ("serial", ctypes.c_ulong), ("send_event", ctypes.c_int),
                ("display", ctypes.c_void_p), ("window", ctypes.c_ulong), ("message_type", ctypes.c_ulong),
                ("format", ctypes.c_int), ("data", ctypes.c_long * 5), ("pad", ctypes.c_long * 12)]

text = sys.argv[1].encode()
for win in prop(root, b"_NET_CLIENT_LIST", b"WINDOW") or []:
    title = prop(win, b"_NET_WM_NAME", b"UTF8_STRING") or b""
    if text in title:
        ev = ClientMessage(type=33, window=win, message_type=x.XInternAtom(dpy, b"WM_PROTOCOLS", 0), format=32)
        ev.data[0] = x.XInternAtom(dpy, b"WM_DELETE_WINDOW", 0)
        x.XSendEvent(dpy, win, 0, 0, ctypes.byref(ev))
        print("closed:", title.decode(errors="replace"))
x.XFlush(dpy)
