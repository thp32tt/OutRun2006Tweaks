"""Windows native control test. No user input; disposable hosted CI only."""
from pathlib import Path
from compile import check
import ctypes as c, ctypes.wintypes as w
import subprocess as sp, time

def exercise(root, launcher, env, read_probe, reset):
    u=c.windll.user32
    enum=c.WINFUNCTYPE(w.BOOL,w.HWND,w.LPARAM)
    u.GetParent.restype=w.HWND
    u.SendMessageTimeoutW.argtypes=[w.HWND,w.UINT,w.WPARAM,w.LPARAM,w.UINT,w.UINT,c.POINTER(c.c_size_t)]
    p=sp.Popen([str(root/launcher)],cwd=root.parent,env=env,stdin=sp.DEVNULL,
               stdout=sp.DEVNULL,stderr=sp.DEVNULL)
    def message(handle,number,wp=0,lp=0):
        val=c.c_size_t()
        check(u.SendMessageTimeoutW(handle,number,wp,lp,2,1200,c.byref(val)),('unresponsive control',handle,number))
        return val.value
    def control_text(h):
        buf=c.create_unicode_buffer(512)
        message(h,13,len(buf),c.addressof(buf)) # WM_GETTEXT, marshalled by Windows.
        return buf.value
    def locate(parent=None):
        handles=[]
        @enum
        def visit(raw,_):
            h=w.HWND(raw); pid=w.DWORD()
            u.GetWindowThreadProcessId(h,c.byref(pid))
            if pid.value==p.pid and u.IsWindowVisible(h):handles.append(h)
            return True
        if parent:u.EnumChildWindows(parent,visit,0)
        else:u.EnumWindows(visit,0)
        return {s:h for h in handles if (s:=control_text(h))}
    def available(handle):
        return bool(u.IsWindowEnabled(handle) and u.IsWindowEnabled(w.HWND(u.GetParent(handle))))
    def wait(label,call,timeout=9):
        end=time.monotonic()+timeout
        while p.poll() is None and time.monotonic()<end:
            value=call()
            if value:return value
            time.sleep(.08)
        windows=locate()
        children=[list(locate(h)) for h in windows.values()]
        raise RuntimeError((label,'never reached',p.poll(),list(windows),children))
    try:
        window=wait('WinForms title',lambda:next((h for t,h in locate().items() if 'OutRun 2006' in t),None))
        def button(prefix):
            return next((h for s,h in locate(window).items() if s.startswith(prefix)),None)
        flat=wait('2D button',lambda:button('2D 실행'))
        headset=wait('VR button',lambda:button('VR 실행'))
        log=wait('Debug checkbox',lambda:button('상세 로그'))
        stock=wait('Stock checkbox',lambda:button('순정 외형'))
        reload=wait('Refresh button',lambda:button('새로 고침'))
        wait('startup finished',lambda:available(reload))
        check(not available(flat) and not available(headset),'empty model folder silently offered AC playback')
        check(not (root/'AC-Portable'/'backup').exists(),'GUI startup changed installed pair')
        (root/'parked').rename(root/'ExternalCars')
        def click(h):
            check(available(h),'disabled control')
            message(h,0x00F5) # BM_CLICK
        click(reload)
        wait('catalog reload',lambda:available(flat) and available(headset))
        def play(h,vr,debug,original=False):
            click(h)
            wait('launched game',lambda:(root/'game.probe').is_file())
            wait('manager startup check',lambda:available(h))
            game,_=read_probe(root,'game')
            check(game['source']==('STOCK' if original else 'KN5') and game['dll']=='11',('GUI selection',game))
            check(game['OUTRUN_AC_MODE']==('VR' if vr else '2D'),'wrong GUI mode')
            check(game['OUTRUN_AC_DEBUG']==('1' if debug else ''),'wrong GUI debug setting')
            if vr:check(read_probe(root,'host')[0]['host']=='11','wrong GUI VR host')
            else:check(not (root/'host.probe').exists(),'GUI 2D started host')
            print('PASS: real WinForms button -> game + paired DLL, VR/debug/stock',vr,debug,original,flush=True)
            reset(root)
        play(flat,False,False)
        check(not (root/'AC-Portable'/'launch.log').exists(),'default launch wrote logs')
        click(log)
        play(headset,True,True)
        trace=root/'AC-Portable'/'launch.log'
        before=trace.read_bytes()
        check(before,'debug selected but no trace')
        click(log)
        click(stock)
        play(flat,False,False,True)
        check(before==trace.read_bytes(),'switching logs OFF did not stop trace')
        u.PostMessageW(window,0x10,0,0)
        check(p.wait(timeout=4)==0,'GUI did not close normally')
    finally:
        if p.poll() is None:p.kill();p.wait(timeout=5)
        if list(root.glob('*.probe')):reset(root)
