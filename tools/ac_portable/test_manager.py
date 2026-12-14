"""Windows-only black-box tests. All inputs here use disposable test doubles."""
import ctypes as ct, hashlib, os, pathlib, subprocess as sp, sys, tempfile, time, shutil, json, zipfile
from ctypes import wintypes as wt
from pathlib import Path
sys.stdout.reconfigure(encoding='utf-8',errors='replace')
sys.stderr.reconfigure(encoding='utf-8',errors='replace')
here=Path(__file__).resolve().parent
def need(cond,msg):
    if not cond: raise RuntimeError(msg)
def invoke(*args, ok=True):
    # A running game's inherited stdout pipe can defer communicate() until it exits.
    launched='--launch' in args and ok
    kwargs=dict(stdin=sp.DEVNULL,stdout=sp.DEVNULL,stderr=sp.DEVNULL) if launched else dict(capture_output=True)
    p=sp.run([manager,*args],cwd=temp,timeout=18,env=env,**kwargs)
    print('test',args,'rc',p.returncode,(p.stderr or b'').decode('utf8','replace')[-400:],flush=True)
    need((p.returncode==0)==ok,'unexpected result for '+repr(args))
    return (p.stderr or b'').decode('utf8','replace').strip()
def preflight_failure(mode,stage,reason,blocked=False):
    # Failure before a child exists must not leave only a stale run or
    # follow a redirected launcher log. OFF must not touch either log.
    log=root/'AC-Portable'/'launch.log'
    state=root/'AC-Portable'/'state.txt'
    previous=log.read_bytes() if log.exists() else b''
    snapshot=pair(),state.read_bytes()
    choice=['--stock'] if stage=='IDLE' else ['--car','missing_model','--slot','2']
    args=['--launch',mode,*choice,'--debug']
    invoke(*args,'off',ok=False)
    need((log.read_bytes() if log.exists() else b'')==previous,'debug off changed launcher log')
    error=invoke(*args,'on',ok=False)
    need(reason in error,'lost original preflight failure: '+error)
    need((pair(),state.read_bytes())==snapshot,'preflight rejection changed install')
    raw=log.read_bytes()
    need(raw.startswith(previous),'lost previous launch records')
    if blocked:
        need(raw==previous,'wrote to a redirected log')
    else:
        rows=raw[len(previous):].decode('utf-8-sig').splitlines()
        receipt='  build='+os.environ.get('GITHUB_SHA','2'*40)+' mode='+mode+' STOP preflight='+stage+' error=InvalidOperationException'
        need(len(rows)==1 and rows[0].endswith(receipt),'missing or unsafe preflight receipt: '+repr(rows))
    print('AC_MANAGER_PREFLIGHT_LOG_PASS',mode,stage,'blocked='+str(blocked),flush=True)
def unavailable_logs():
    logs=root/'AC-Logs'
    log=root/'AC-Portable'/'launch.log'
    logs.write_bytes(b'keep this file')
    outside=temp/'external.log'
    outside.write_bytes(b'keep this log')
    os.link(outside,log)
    preflight_failure('2d','AC_LOG_DIRECTORY','AC-Logs',blocked=True)
    need(outside.read_bytes()==b'keep this log','linked log was changed')
    log.unlink()
    for mode in ('2d','vr'):
        preflight_failure(mode,'AC_LOG_DIRECTORY','AC-Logs')
    need(logs.read_bytes()==b'keep this file','invalid log location changed')
    logs.unlink()
def refresh_selection():
    # Separate catalog with no model data: drive the real Form and its posted
    # refresh completions, then inspect preflight receipts without a launch.
    copy=temp/'refresh'
    copy.mkdir()
    for name in (manager.name,'OR2006C2C.exe',ini.name):
        shutil.copyfile(root/name,copy/name)
    helper=temp/'refresh.cs'
    helper.write_text(r'''
using System;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Threading;
using System.Windows.Forms;
class Refresh {
    static Form form;
    static T Get<T>(string id) where T:Control {return (T)form.Controls.Find(id,true).Single();}
    static void Need(bool ok,string message){if(!ok)throw new Exception(message);}
    static void Ready(){
        var timer=Stopwatch.StartNew();
        do {
            Application.DoEvents();
            if(Get<Button>("Reload").Enabled)return;
            Thread.Sleep(10);
        } while(timer.ElapsedMilliseconds<8000);
        throw new Exception("Scan did not finish");
    }
    static void Click(string name){
        var button=Get<Button>(name);Need(button.Enabled,name+" disabled");
        button.PerformClick();Ready();
    }
    [STAThread] static void Main(string[] args){
        var root=args[0];var cars=Path.Combine(root,"ExternalCars","AssettoCorsa","Cars");
        const string skin="01 - Red";
        foreach(string source in new[]{"f40_input","f50_input"})
            Directory.CreateDirectory(Path.Combine(cars,source,"skins",skin));
        Application.EnableVisualStyles();Application.SetCompatibleTextRenderingDefault(false);
        var asm=Assembly.LoadFrom(Path.Combine(root,"00-AC-MANAGER.exe"));
        using(form=(Form)Activator.CreateInstance(asm.GetType("Manager"),true)){
            form.Show();Ready();
            var car=Get<ComboBox>("Cars");var target=Get<ComboBox>("Slots");var skins=Get<ComboBox>("Skins");
            var stock=Get<CheckBox>("Stock");var debug=Get<CheckBox>("Debug");
            Func<bool> play=()=>Get<Button>("Play2D").Enabled&&Get<Button>("PlayVR").Enabled;
            Func<bool> blocked=()=>!Get<Button>("Play2D").Enabled&&!Get<Button>("PlayVR").Enabled;
            Need(target.SelectedIndex==2&&skins.SelectedIndex==0&&play(),"initial choice");
            debug.Checked=true;
            foreach(int id in new[]{11,2}){
                string name=id==11?"f50_input":"f40_input";
                car.SelectedItem=name;Ready();target.SelectedIndex=id;
                Need(skins.SelectedIndex==0,"imported skin from a different car");
                skins.SelectedItem=skin;Need(skins.SelectedIndex==1,"missing test skin");
                Directory.CreateDirectory(Path.Combine(cars,name,"skins","00 - New"));
                foreach(string mode in new[]{"2d","vr"}){
                    Click("Reload");
                    Need((string)car.SelectedItem==name&&target.SelectedIndex==id&&debug.Checked,"changed target or flags");
                    Need((string)skins.SelectedItem==skin&&skins.SelectedIndex==2,"lost skin after rescan");
                    // No KN5 files: log the exact Play request but never install or start children.
                    Click(mode=="2d"?"Play2D":"PlayVR");
                    var rows=File.ReadAllLines(Path.Combine(root,"AC-Portable","launch.log"));
                    Need(rows.Last(x=>x.Contains(" mode="+mode+" stock=False")).Contains(
                        " car="+name+" slot="+id+" slot_kind=menu skin="+skin+" debug=on"),"wrong launch choice");
                    Need(!rows.Any(x=>x.Contains(" START pid=")),"unexpected launch");
                }
            }
            var current=Path.Combine(cars,"f40_input");
            var named=Path.Combine(current,"skins",skin);var moved=Path.Combine(root,"moved-red");
            Directory.Move(named,moved);
            Click("Reload");Click("Reload");
            Need(skins.Items.Count==2&&skins.SelectedIndex<0&&blocked(),"silently chose another skin");
            Directory.Move(moved,named);Click("Reload");
            Need(skins.SelectedIndex<0&&blocked(),"missing choice resolved without input");
            skins.SelectedItem=skin;Need(play(),"cannot reselect skin");
            Directory.Move(Path.Combine(current,"skins"),Path.Combine(root,"moved-skins"));
            Click("Reload");Click("Reload");
            Need(skins.Enabled&&skins.SelectedIndex<0&&blocked(),"silently changed to embedded paint");
            stock.Checked=true;Need(play(),"stock unavailable");stock.Checked=false;Need(blocked(),"stock bypass");
            skins.SelectedIndex=0;Need(play(),"explicit default unavailable");
            Directory.Move(current,Path.Combine(root,"moved-car"));
            Click("Reload");Click("Reload");
            Need(car.SelectedIndex<0&&blocked(),"silently chose another car");
            stock.Checked=true;Need(play(),"stock unavailable without source");
            stock.Checked=false;Need(blocked(),"stock bypass without source");
            car.SelectedIndex=0;Ready();Need(skins.SelectedIndex==0&&target.SelectedIndex==2&&play(),"cannot reselect");
            // The native resolver rejects spaces at the end of the first stem.
            // A bad model header proves allowed names reached the next gate safely.
            string folder=Path.Combine(cars,"f50_input");
            Directory.CreateDirectory(Path.Combine(folder,"data"));
            File.WriteAllText(Path.Combine(folder,"data","analog_instruments.ini"),"fixture");
            File.WriteAllBytes(Path.Combine(folder,"f50_input.kn5"),new byte[36]);
            var names=new[]{"Red .01","Red. 01","Pack. Red .01"};
            foreach(var item in names)Directory.CreateDirectory(Path.Combine(folder,"skins",item));
            Click("Reload");
            var notice=form.Controls.OfType<Label>().Single();
            foreach(var item in names)foreach(var button in new[]{"Play2D","PlayVR"}){
                skins.SelectedItem=item;Need((string)skins.SelectedItem==item,"missing skin name");
                Click(button);
                string code=item=="Red .01"?"KN5_SKIN_NAME_INVALID":"KN5_SIGNATURE";
                Need(notice.Text.Contains(code)&&File.ReadAllLines(Path.Combine(root,"AC-Portable","launch.log")).Last().Contains(code),
                    "wrong skin preflight message: "+notice.Text);
            }
            Console.WriteLine("AC_SKIN_NAME_UI_PASS");
            form.Close();
        }
        Console.WriteLine("AC_REFRESH_SELECTION_PASS");
    }
}
''',encoding='utf-8')
    exe=temp/'refresh-test.exe'
    sp.check_call([csc,'/nologo','/target:exe','/platform:x64','/r:System.Windows.Forms.dll',
                   '/r:System.Drawing.dll','/out:'+str(exe),str(helper)],timeout=40)
    sp.check_call([exe,copy],cwd=temp,timeout=45,env=env)
    log=copy/'AC-Portable'/'launch.log'
    for mode in ('2d','vr'):
        for debug in ('off','on'):
            prior=log.read_bytes()
            p=sp.run([copy/manager.name,'--launch',mode,'--car','f50_input','--slot','2','--skin','Red .01',
                      '--debug',debug],cwd=temp,timeout=18,env=env,capture_output=True)
            need(p.returncode==1 and b'KN5_SKIN_NAME_INVALID' in p.stderr,'wrong CLI skin rejection')
            after=log.read_bytes()
            need(after==prior if debug=='off' else after.startswith(prior) and b'STOP KN5_SKIN_NAME_INVALID' in after[len(prior):],
                 'wrong CLI skin diagnostics')
    print('AC_SKIN_NAME_CLI_PASS',flush=True)
    need(not (copy/'AC-Portable'/'state.txt').exists(),'scan installed a pair')
    need(not any(copy.glob('*.probe')),'scan launched a child')

def run_ui():
    p=sp.Popen([manager],cwd=temp,env=env)
    win=ct.windll.user32
    cb=ct.WINFUNCTYPE(wt.BOOL,wt.HWND,wt.LPARAM)
    windows=[]
    @cb
    def visit(h,_):
        pid=wt.DWORD()
        win.GetWindowThreadProcessId(wt.HWND(h),ct.byref(pid))
        if p.pid==pid.value and win.IsWindowVisible(wt.HWND(h)):
            b=ct.create_unicode_buffer(200)
            win.GetWindowTextW(wt.HWND(h),b,len(b))
            if 'OutRun' in b.value and 'AC' in b.value: windows.append(h)
        return True
    for _ in range(70):
        win.EnumWindows(visit,0)
        if windows: break
        time.sleep(.1)
    need(windows,'no visible real manager')
    time.sleep(.6)
    win.PostMessageW(wt.HWND(windows[0]),0x10,0,0)
    need(p.wait(timeout=6)==0,'GUI failed to close')
    print('GUI real visible form PASS')
def stop_children(probes):
    # Pin both live probe processes before signalling. A stop file is a
    # request, not proof that WinForms has exited or released the game image.
    k=ct.WinDLL('kernel32',use_last_error=True)
    k.OpenProcess.argtypes=(wt.DWORD,wt.BOOL,wt.DWORD)
    k.OpenProcess.restype=wt.HANDLE
    k.QueryFullProcessImageNameW.argtypes=(wt.HANDLE,wt.DWORD,wt.LPWSTR,ct.POINTER(wt.DWORD))
    k.WaitForMultipleObjects.argtypes=(wt.DWORD,ct.POINTER(wt.HANDLE),wt.BOOL,wt.DWORD)
    k.WaitForMultipleObjects.restype=wt.DWORD
    k.CloseHandle.argtypes=(wt.HANDLE,)
    handles=[]
    try:
        for name,lines in probes:
            pid=int(lines[9])
            h=k.OpenProcess(0x100000|0x1000,False,pid) # SYNCHRONIZE | QUERY_LIMITED_INFORMATION
            need(h,'cannot pin test process '+name+': '+str(ct.get_last_error()))
            handles.append(h)
            path=ct.create_unicode_buffer(32768)
            size=wt.DWORD(len(path))
            need(k.QueryFullProcessImageNameW(h,0,path,ct.byref(size)) and
                 os.path.samefile(path.value,root/name),'wrong test process '+name)
        (root/'stop-fixture').write_bytes(b'done')
        count=len(handles)
        status=k.WaitForMultipleObjects(count,(wt.HANDLE*count)(*handles),True,10000)
        need(status==0,'fixture exit wait failed: '+str(status))
        print('OWNED_FIXTURE_EXIT_PASS',[(name,lines[9]) for name,lines in probes],flush=True)
    finally:
        for h in handles:k.CloseHandle(h)
def child(mode,debug,stock=False,car_name='ferrari_f50_1995',slot='2'):
    for file in root.glob('*.probe'): file.unlink()
    (root/'stop-fixture').unlink(missing_ok=True)
    args=['--stock'] if stock else ['--car',car_name,'--slot',slot,'--skin','01 - red']
    log=root/'AC-Portable'/'launch.log'
    before=log.read_bytes() if log.exists() else b''
    invoke('--launch',mode,*args,'--debug',debug)
    after=log.read_bytes() if log.exists() else b''
    need(after.startswith(before),'lost previous launcher records')
    delta=after[len(before):].decode('utf-8-sig')
    if debug=='on':
        need(' mode='+mode+' ' in delta and 'game START pid=' in delta and
             ('host START pid=' in delta)==(mode=='vr'),'missing current launch record')
    else:need(after==before,'logging while off')
    invoke('--restore',ok=False)
    for _ in range(100):
        if (root/'OR2006C2C.exe.probe').is_file() and (mode=='2d' or (root/'outrun-vr-host.exe.probe').is_file()):break
        time.sleep(.1)
    got=(root/'OR2006C2C.exe.probe').read_text(encoding='utf-8-sig').splitlines()
    print('process evidence',got,flush=True)
    need(got[0]==mode.upper() and got[1]==('1' if debug=='on' else '-'),'wrong launch identity')
    need(got[2:7]==(['-']*5 if stock else ['1','1',car_name,slot,'01 - red']),'wrong catalog selection')
    need(got[7]==('1' if mode=='vr' else '0'),'wrong mode')
    need(got[10]==('1' if debug=='on' else '0'),'game file log switch')
    need(('-VR.Enabled='+str(mode=='vr').lower()) in got[8] and '-VR.FileLogging='+str(debug=='on').lower() in got[8],'argument mismatch')
    need((root/'outrun-vr-host.exe.probe').exists()==(mode=='vr'),'host mismatch')
    if mode=='vr':
        host=(root/'outrun-vr-host.exe.probe').read_text(encoding='utf-8-sig').splitlines()
        need(host[1]=='-' and host[7]=='1','host inherited diagnostic switch')
        need(host[10]==got[10],'host file log switch')
    probes=[('OR2006C2C.exe',got)]
    if mode=='vr':probes.append(('outrun-vr-host.exe',host))
    stop_children(probes)
def abort_and_retry(mode):
    # Failure after successful prewarm must not strand an invisible host.
    for p in root.glob('*.probe'):p.unlink()
    (root/'stop-fixture').unlink(missing_ok=True)
    failure=root/'startup-failure'
    displaced=root/'missing-while-starting'
    failure.write_text(mode)
    try:
        with tempfile.TemporaryFile() as err:
            p=sp.run([manager,'--launch','vr','--stock','--debug','on'],cwd=root,env=env,
                     timeout=10,stdout=sp.DEVNULL,stderr=err)
            err.seek(0)
            msg=err.read().decode('utf-8','replace')
        need(p.returncode==1 and msg.strip(),'expected visible failure '+mode)
        need((root/(host+'.probe')).is_file(),'did not reach VR prewarm')
        need((root/'AC-Portable'/'launch.log').read_text(encoding='utf-8-sig').count('aborted prewarm host pid=')>=1,
             'no receipt for exact owned-host cleanup')
        if mode=='missing':need(displaced.exists(),'fake host did not move test game')
        else:need('23' in msg,'game failure code lost: '+msg)
    finally:
        failure.unlink()
        if displaced.exists():displaced.rename(root/'OR2006C2C.exe')
    child('2d','off',stock=True)
    print('VR failed game + immediate retry PASS',mode,flush=True)
def delayed_exit_and_retry(small=False):
    # Cross the initial gate. Neither manager exit nor the 2.5 s preflight
    # may dispose the owned process handles while no game window exists.
    for p in root.glob('*.probe'): p.unlink()
    (root/'stop-fixture').unlink(missing_ok=True)
    log=root/'AC-Portable'/'launch.log'
    prior=log.read_bytes()
    failure=root/'startup-failure'
    failure.write_text('small' if small else '3500')
    try:
        with sp.Popen([manager,'--launch','vr','--stock','--debug','on'],cwd=root,env=env,
                      stdin=sp.DEVNULL,stdout=sp.DEVNULL,stderr=sp.DEVNULL) as p:
            need(p.wait(timeout=12) in (0,1),'unexpected late-exit launcher failure')
        delta=log.read_bytes()[len(prior):].decode('utf-8-sig')
        pid=(root/(host+'.probe')).read_text(encoding='utf-8-sig').splitlines()[9]
        need('aborted prewarm host pid='+pid+' ' in delta and 'code=23' in delta,
             'delayed game exit left a prewarmed host: '+delta)
        if small:need((root/'small-window').is_file(),'tiny visible main window not witnessed')
    finally:
        failure.unlink()
    child('2d','off',stock=True)
    invoke('--restore')
    need(pair()==stock,'late failure blocked restore')
    print('VR','small-window' if small else 'no-window','late exit 3500 ms + 2D retry + restore PASS',flush=True)

def slow_window():
    flag=root/'slow-window'
    flag.write_text('3500')
    try:
        child('vr','on',stock=True)
        for name in ('window-shown','host-alive-on-stop','game-alive-on-stop'):
            need((root/name).exists(),'late visible window or owned process lost: '+name)
            (root/name).unlink()
    finally:
        flag.unlink()
    print('VR slow real window 3500 ms, live game and host preserved PASS (second window)',flush=True)

def unrelated_host():
    # Independently started host must remain alive; never select a kill target by name.
    with sp.Popen([temp/host],cwd=temp,env=env,stdin=sp.DEVNULL,stdout=sp.DEVNULL,stderr=sp.DEVNULL) as p:
        try:
            for _ in range(60):
                if (temp/(host+'.probe')).is_file():break
                time.sleep(.05)
            need((temp/(host+'.probe')).is_file(),'foreign host missing')
            preflight_failure('vr','IDLE',host)
            need(p.poll() is None,'unrelated pre-existing host was terminated')
        finally:
            (temp/'stop-fixture').write_bytes(b'finish')
            p.wait(timeout=5)
    print('foreign host remains alive PASS',flush=True)
def pair():
    return tuple((root/n).read_bytes() for n in (dll,host))
def seed(p):
    for n,b in zip((dll,host),p): (root/n).write_bytes(b)
def sha(data): return hashlib.sha256(data).hexdigest()

with tempfile.TemporaryDirectory() as d:
    temp=Path(d)
    csc=Path(os.environ['SystemRoot'])/'Microsoft.NET/Framework64/v4.0.30319/csc.exe'
    root=temp/'게임 복사 (1) & 100%!'
    root.mkdir()
    dll,host='dinput8.dll','outrun-vr-host.exe'
    env=dict(os.environ)
    env.update({key:'stale' for key in ['OUTRUN_AC_ALL_VIEWS','OUTRUN_AC_DEBUG','OUTRUN_VR_FILE_LOG','OUTRUN_VR_LAUNCH','OUTRUN_VR_ASSETTO_KN5_TEST','OUTRUN_VR_ASSETTO_KN5_CAR','OUTRUN_VR_ASSETTO_KN5_SKIN','OUTRUN_VR_ASSETTO_KN5_SLOT']})
    env.update(PATH=str(temp),PSModulePath=str(temp),ComSpec=str(temp/'missing.exe'))
    need((here/'build.py').is_file() and (here/'Manager.cs').is_file(),'missing compiled manager build and entry point; legacy CMD/PS is not a portable manager')
    source=temp/'probe.cs'
    source.write_text('''
using System;
using System.IO;
class Probe {
 static System.Windows.Forms.Form SmallWindow() {
    var small=new System.Windows.Forms.Form();
    small.FormBorderStyle=System.Windows.Forms.FormBorderStyle.None;
    small.ClientSize=new System.Drawing.Size(160,100);
    small.Show();
    using(var self=System.Diagnostics.Process.GetCurrentProcess()){
       if(self.MainWindowHandle!=small.Handle || small.ClientSize.Width>=320 || small.ClientSize.Height>=200)
          Environment.Exit(24);
    }
    return small;
 }
 [STAThread]
 static void Main(string[] args) {
   string p=Path.GetFileName(System.Reflection.Assembly.GetExecutingAssembly().Location);
   string k="OUTRUN_VR_ASSETTO_KN5_"; var v=new System.Collections.Generic.List<string>();
   foreach(string n in new[]{"OUTRUN_AC_MODE","OUTRUN_AC_DEBUG","OUTRUN_AC_ALL_VIEWS",k+"TEST",k+"CAR",k+"SLOT",k+"SKIN","OUTRUN_VR_LAUNCH"})
      v.Add(Environment.GetEnvironmentVariable(n)??"-");
   v.Add(string.Join(" ",args));
   v.Add(System.Diagnostics.Process.GetCurrentProcess().Id.ToString(System.Globalization.CultureInfo.InvariantCulture));
   v.Add(Environment.GetEnvironmentVariable("OUTRUN_VR_FILE_LOG")??"-");
   File.WriteAllLines(p+".probe.tmp",v);
   File.Move(p+".probe.tmp",p+".probe");
   if(File.Exists("startup-failure")){
      string type=File.ReadAllText("startup-failure");
      if(p=="outrun-vr-host.exe" && type=="missing")
          File.Move("OR2006C2C.exe","missing-while-starting");
      if(p=="OR2006C2C.exe" && type!="missing"){
          if(type=="small"){
              using(var popup=SmallWindow())
              using(var timer=new System.Windows.Forms.Timer()){
                  File.WriteAllText("small-window","visible, not usable");
                  timer.Interval=3500; timer.Tick+=delegate{popup.Close();System.Windows.Forms.Application.ExitThread();};
                  timer.Start(); System.Windows.Forms.Application.Run();
              }
          }else System.Threading.Thread.Sleep(int.Parse(type));
          Environment.Exit(23);
      }
   }
   bool slow=File.Exists("slow-window"),game=p=="OR2006C2C.exe";
   System.Windows.Forms.Form form=null,owner=null;
   if(game && Environment.GetEnvironmentVariable("OUTRUN_AC_MODE")=="VR"){
      if(slow)System.Threading.Thread.Sleep(int.Parse(File.ReadAllText("slow-window")));
      form=new System.Windows.Forms.Form();
      form.ClientSize=new System.Drawing.Size(640,480);
      form.Text="AC launch test fixture";
      if(slow){
          // The only unowned main window is too small; the real host also
          // accepts an owned top-level game window with a usable client.
          owner=SmallWindow(); form.Show(owner);
          using(var self=System.Diagnostics.Process.GetCurrentProcess()){
              if(self.MainWindowHandle!=owner.Handle || !form.Visible || form.ClientSize.Width<320 || form.ClientSize.Height<200)
                  Environment.Exit(25);
          }
          File.WriteAllText("window-shown","yes");
      }else form.Show();
   }
   for(int i=0;i<300&&!File.Exists("stop-fixture");i++){
      if(form!=null)System.Windows.Forms.Application.DoEvents();
      System.Threading.Thread.Sleep(50);
   }
   if(slow && File.Exists("stop-fixture"))
      File.WriteAllText(game?"game-alive-on-stop":"host-alive-on-stop","yes");
   if(form!=null)form.Dispose();
   if(owner!=null)owner.Dispose();
 }
}''')
    sp.check_call([csc,'/nologo','/r:System.Windows.Forms.dll','/r:System.Drawing.dll','/target:winexe','/platform:x86','/out:'+str(root/'OR2006C2C.exe'),str(source)],timeout=40)
    sp.check_call([csc,'/nologo','/r:System.Windows.Forms.dll','/r:System.Drawing.dll','/target:winexe','/platform:x64','/out:'+str(temp/host),str(source)],timeout=40)
    (temp/dll).write_bytes(b'replacement dll')
    stock=(b'stock dll',b'stock host')
    new=((temp/dll).read_bytes(),(temp/host).read_bytes())
    seed(stock)
    ini=root/'OutRun2006Tweaks.ini'
    ini.write_bytes(b'preserve user settings')
    old=root/'FERRARI16_BACKUP_keep'
    old.mkdir()
    (old/'manifest.json').write_bytes(b'keep old receipts')
    car=root/'ExternalCars'/'AssettoCorsa'/'Cars'/'ferrari_f50_1995'
    (car/'skins'/'01 - red').mkdir(parents=True)
    (car/'data').mkdir()
    (car/'data'/'analog_instruments.ini').write_bytes(b'untouched gauge')
    body=car/(car.name+'.kn5')
    plausible=b'sc6969'+b'\x05\0\0\0'+b'x'*64
    body.write_bytes(plausible)
    sp.check_call([sys.executable,here/'build.py','--dll',temp/dll,'--host',temp/host,'--sha',os.environ.get('GITHUB_SHA','2'*40),'--out',root,'--fixture',root],timeout=45)
    manager=root/'00-AC-MANAGER.exe'
    (root/'00-START-AC.bat').write_bytes(b'@echo stale>legacy-used')
    run_ui()
    refresh_selection()
    need(pair()==stock,'GUI automatically installed')
    invoke('--check',ok=False)
    invoke('--launch','2d','--car','..','--slot','2','--debug','off',ok=False)
    invoke('--launch','2d','--car',car.name,'--slot','15','--debug','off',ok=False)
    invoke('--launch','2d','--car',car.name,'--slot','2','--skin','missing','--debug','off',ok=False)
    model_cmd=['--launch','2d','--car',car.name,'--slot','2','--debug','off']
    for malformed in (b'x'*36,b'sc6969'+b'\x04\0\0\0'+b'x'*64,plausible[:35]):
        body.write_bytes(malformed)
        invoke(*model_cmd,ok=False)
        need(not (root/'OR2006C2C.exe.probe').exists(),'started on corrupt model header')
    body.write_bytes(plausible)
    misnamed=car/'other.kn5'
    body.rename(misnamed)
    invoke(*model_cmd,ok=False)
    (car/'data'/'lods.ini').write_bytes(b'\xef\xbb\xbf \t\r\n')
    invoke(*model_cmd,ok=False)
    misnamed.rename(body)
    need(pair()==stock,'invalid selection wrote runtime files')
    seed((stock[0],new[1]))
    invoke('--install',ok=False)
    seed(stock)
    invoke('--install')
    need(pair()==new,'install mismatch')
    invoke('--check')
    invoke('--install')
    backup=root/'AC-Portable'/'backup'
    need((backup/dll).read_bytes()==stock[0],'lost initial rollback')
    (backup/dll).write_bytes(b'corrupt')
    invoke('--restore',ok=False)
    need(pair()==new,'corrupt backup used')
    (backup/dll).write_bytes(stock[0])
    invoke('--restore')
    need(pair()==stock,'restore mismatch')
    child('2d','off')
    need(not (root/'AC-Portable'/'launch.log').exists(),'logging while off')
    unavailable_logs()
    alternate=car/'alt-mesh.kn5'
    body.rename(alternate)
    (car/'data'/'lods.ini').write_bytes(b'[LOD_0]\r\nFILE=alt-mesh.kn5\r\n')
    (car/'broken-extra.kn5').write_bytes(b'')
    child('vr','on')
    (car/'broken-extra.kn5').unlink()
    alternate.rename(body)
    (car/'data'/'lods.ini').unlink()
    need((root/'AC-Portable'/'launch.log').stat().st_size>0,'no manager log')
    child('2d','off',stock=True)
    child('vr','off',stock=True)
    child('2d','on')
    for reason in ('0','1200','missing'):abort_and_retry(reason)
    delayed_exit_and_retry()
    delayed_exit_and_retry(small=True)
    slow_window()
    unrelated_host()
    invoke('--restore')
    need(not (root/'legacy-used').exists() and (root/'00-START-AC.bat').read_bytes()==b'@echo stale>legacy-used','old batch launched or altered')
    need(pair()==stock and ini.read_bytes()==b'preserve user settings','stock/settings changed')
    need((old/'manifest.json').read_bytes()==b'keep old receipts' and body.read_bytes()==plausible,'marker/car changed')
    bad=temp/'OutRun_vr'
    shutil.copytree(root,bad)
    manager=bad/manager.name
    invoke('--install',ok=False)
    need((bad/dll).read_bytes()==stock[0],'protected folder changed')
    # A copied kit with a different approved original pair, moved before first
    # use. Only the old temporary backup filename would exceed MAX_PATH.
    old_root=root
    root=temp/'before move'
    root.mkdir()
    for f in (ini,old_root/'OR2006C2C.exe'):shutil.copyfile(f,root/f.name)
    alternate_stock=(b'B original dll',b'B original host')
    seed(alternate_stock)
    model=root/'ExternalCars'/'AssettoCorsa'/'Cars'/'m'
    (model/'skins'/'01 - red').mkdir(parents=True)
    (model/'data').mkdir()
    (model/'data'/'analog_instruments.ini').write_bytes(b'analog')
    (model/'m.kn5').write_bytes(plausible)
    sp.check_call([sys.executable,here/'build.py','--dll',temp/dll,'--host',temp/host,'--sha',os.environ.get('GITHUB_SHA','2'*40),'--out',root,'--fixture',root],timeout=45)
    root=root.rename(temp/'긴 복사본 (2) & 100%!'.ljust(190-len(str(temp))-1,'x'))
    need(len(str(root))==190,'copy path fixture length')
    manager=root/manager.name
    work=root/'AC-Portable'
    for mode,debug in [('2d','on'),('vr','off')]:
        child(mode,debug,car_name='m',slot='11')
        need(pair()==new,'unexpected implicit restore on game exit')
        if mode=='2d':receipt=(work/'state.txt').read_bytes()
        invoke('--restore')
        need(pair()==alternate_stock and (work/'state.txt').read_bytes()==receipt,'wrong copy restored')
        need({f.name for f in work.iterdir()}=={'backup','state.txt','launch.log'},'stranded staging entry')
    need((root/ini.name).read_bytes()==ini.read_bytes() and (old_root/dll).read_bytes()==stock[0],'other copy changed')
    print('AC_MOVED_COPY_PASS root=190 2D slot=11 / explicit restore / VR / original B retained',flush=True)
    print('AC_PORTABLE_FIXTURE_PASS: no shell PATH, 2D, VR, selection, GUI, backup, rollback, rejected errors; no retail or optical validation')
