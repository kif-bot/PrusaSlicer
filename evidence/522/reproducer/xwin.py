# Minimal Xlib via ctypes: un-maximize and resize a top-level window through the window manager.
import ctypes, ctypes.util, sys, time
X = ctypes.cdll.LoadLibrary(ctypes.util.find_library("X11"))
X.XOpenDisplay.restype = ctypes.c_void_p
X.XOpenDisplay.argtypes = [ctypes.c_char_p]
X.XDefaultRootWindow.restype = ctypes.c_ulong
X.XDefaultRootWindow.argtypes = [ctypes.c_void_p]
X.XInternAtom.restype = ctypes.c_ulong
X.XInternAtom.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_int]
X.XSendEvent.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.c_int, ctypes.c_long, ctypes.c_void_p]
X.XMoveResizeWindow.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.c_int, ctypes.c_int, ctypes.c_uint, ctypes.c_uint]
X.XFlush.argtypes = [ctypes.c_void_p]
X.XSync.argtypes = [ctypes.c_void_p, ctypes.c_int]

class XClientMessageEvent(ctypes.Structure):
    _fields_ = [("type", ctypes.c_int), ("serial", ctypes.c_ulong), ("send_event", ctypes.c_int),
                ("display", ctypes.c_void_p), ("window", ctypes.c_ulong), ("message_type", ctypes.c_ulong),
                ("format", ctypes.c_int), ("data", ctypes.c_long * 5)]

class XEvent(ctypes.Union):
    _fields_ = [("xclient", XClientMessageEvent), ("pad", ctypes.c_long * 24)]

def client_message(d, win, mtype, data):
    ev = XEvent()
    ev.xclient.type = 33  # ClientMessage
    ev.xclient.send_event = 1
    ev.xclient.display = d
    ev.xclient.window = win
    ev.xclient.message_type = X.XInternAtom(d, mtype, 0)
    ev.xclient.format = 32
    for i, v in enumerate(data):
        ev.xclient.data[i] = v
    root = X.XDefaultRootWindow(d)
    X.XSendEvent(d, root, 0, (1 << 20) | (1 << 19), ctypes.byref(ev))  # SubstructureRedirect|Notify

def unmaximize_resize(win, w, h):
    d = X.XOpenDisplay(None)
    mv = X.XInternAtom(d, b"_NET_WM_STATE_MAXIMIZED_VERT", 0)
    mh = X.XInternAtom(d, b"_NET_WM_STATE_MAXIMIZED_HORZ", 0)
    client_message(d, win, b"_NET_WM_STATE", [0, mv, mh, 1, 0])  # 0 = remove
    X.XSync(d, 0); time.sleep(0.5)
    # _NET_MOVERESIZE_WINDOW: gravity + flags(x,y,w,h set) , source indication 1
    flags = (1 << 8) | (1 << 9) | (1 << 10) | (1 << 11) | (1 << 12)
    client_message(d, win, b"_NET_MOVERESIZE_WINDOW", [flags | 1, 0, 0, w, h])
    X.XSync(d, 0); time.sleep(0.3)
    X.XMoveResizeWindow(d, win, 0, 0, w, h)
    X.XSync(d, 0)

if __name__ == "__main__":
    unmaximize_resize(int(sys.argv[1], 0), int(sys.argv[2]), int(sys.argv[3]))
