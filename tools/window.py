"""Hilfen zum Prüfen: Show Me fernsteuern, seinen Verbrauch messen und nur sein eigenes Fenster aufnehmen. Braucht Python und Pillow."""
import ctypes as C, ctypes.wintypes as W, time, sys, subprocess, os
from PIL import Image
u=C.WinDLL('user32',use_last_error=True);g=C.WinDLL('gdi32');k=C.WinDLL('kernel32',use_last_error=True);ps=C.WinDLL('psapi')
u.SetProcessDpiAwarenessContext(C.c_void_p(-4))
EXE=os.environ.get('SM_EXE',os.path.join(os.path.dirname(os.path.abspath(__file__)),'..','build','Release','ShowMe.exe'))
u.FindWindowW.restype=W.HWND;u.GetDC.restype=W.HDC;u.GetDC.argtypes=[W.HWND]
g.CreateCompatibleDC.restype=W.HDC;g.CreateCompatibleDC.argtypes=[W.HDC];g.CreateCompatibleBitmap.restype=W.HBITMAP;g.CreateCompatibleBitmap.argtypes=[W.HDC,C.c_int,C.c_int]
g.SelectObject.argtypes=[W.HDC,W.HANDLE];g.DeleteObject.argtypes=[W.HANDLE];g.DeleteDC.argtypes=[W.HDC];u.ReleaseDC.argtypes=[W.HWND,W.HDC]
g.GetDIBits.argtypes=[W.HDC,W.HBITMAP,W.UINT,W.UINT,C.c_void_p,C.c_void_p,W.UINT];u.PrintWindow.argtypes=[W.HWND,W.HDC,W.UINT]
u.PostMessageW.argtypes=[W.HWND,W.UINT,W.WPARAM,W.LPARAM];u.SendMessageW.argtypes=[W.HWND,W.UINT,W.WPARAM,W.LPARAM]
k.OpenProcess.restype=W.HANDLE;k.OpenProcess.argtypes=[W.DWORD,W.BOOL,W.DWORD]
class PMC(C.Structure):
    _fields_=[('cb',W.DWORD),('pf',W.DWORD)]+[(n,C.c_size_t) for n in('peakws','ws','qpp','qp','qpnp','qnp','pagefile','peakpage','priv','pws','commit')]+[]
class PMC2(C.Structure):
    _fields_=[('cb',W.DWORD),('pf',W.DWORD)]+[(n,C.c_size_t) for n in('peakws','ws','qpp','qp','qpnp','qnp','pagefile','peakpage','priv','pws')]+[('commit',C.c_uint64)]
def tray(): return u.FindWindowW('ShowMe.Tray',None)
def fly(): return u.FindWindowW('ShowMe.Flyout',None)
def pid():
    p=W.DWORD();h=tray();u.GetWindowThreadProcessId(W.HWND(h),C.byref(p)) if h else None;return p.value
def cmd(i): u.PostMessageW(tray(),0x8000+3,i,0)   # 1 öffnen, 2 Einstellungen, 4 Pause, 5 Beenden
def stat(p=None):
    h=k.OpenProcess(0x1000|0x10,False,p or pid())
    if not h: return None
    c=[W.FILETIME() for _ in range(4)];k.GetProcessTimes(W.HANDLE(h),*[C.byref(x) for x in c])
    t=sum((x.dwHighDateTime<<32|x.dwLowDateTime) for x in c[2:])/1e7
    m=PMC2();m.cb=C.sizeof(m)
    ps.GetProcessMemoryInfo(W.HANDLE(h),C.byref(m),m.cb)
    n=W.DWORD();k.GetProcessHandleCount(W.HANDLE(h),C.byref(n))
    r=dict(cpu=t,pws=m.pws/2**20,ws=m.ws/2**20,priv=m.priv/2**20,handles=n.value,gdi=u.GetGuiResources(W.HANDLE(h),0),user=u.GetGuiResources(W.HANDLE(h),1))
    k.CloseHandle(W.HANDLE(h));return r
def shot(path,h=None):
    h=W.HWND(h or fly());r=W.RECT();u.GetClientRect(h,C.byref(r));w,b=r.right,r.bottom
    if not w: return None
    d=u.GetDC(None);m=g.CreateCompatibleDC(d);bm=g.CreateCompatibleBitmap(d,w,b);o=g.SelectObject(m,bm);u.PrintWindow(h,m,3)
    bi=(C.c_uint32*10)(40,w,(-b)&0xffffffff,1|32<<16);buf=(C.c_char*(w*b*4))();g.SelectObject(m,o);g.GetDIBits(m,bm,0,b,buf,bi,0)
    g.DeleteObject(bm);g.DeleteDC(m);u.ReleaseDC(None,d)
    Image.frombuffer('RGB',(w,b),bytes(buf),'raw','BGRX',0,1).save(path);return w,b
def key(v): u.SendMessageW(fly(),0x100,v,0)
def click(x,y):  # DIP
    s=u.GetDpiForWindow(W.HWND(fly()))/96;l=int(y*s)<<16|int(x*s);u.SendMessageW(fly(),0x202,0,l)
def show(t): 
    s=stat();print(t,'-' if not s else ' '.join(f'{a}={b:.2f}' if isinstance(b,float) else f'{a}={b}' for a,b in s.items()),flush=True)
