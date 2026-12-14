// Windows .NET Framework GUI. No interpreter or compiler on player machines.
// The embedded hashes are integrity checks, not signatures. Accept complete pairs only.
using System;
using System.Text;
using System.IO;
using System.Linq;
using System.Drawing;
using System.Windows.Forms;
using System.Collections.Generic;
using System.Diagnostics;
using System.Reflection;
using System.Runtime.InteropServices;
using Microsoft.Win32.SafeHandles;
using System.Security.Cryptography;
using System.Text.RegularExpressions;
using System.Threading;

internal static class Kit {
    internal static readonly string Root=Path.GetDirectoryName(Assembly.GetExecutingAssembly().Location);
    internal static readonly string Work=Path.Combine(Root,"AC-Portable");
    internal static readonly string Backup=Path.Combine(Work,"backup");
    internal static readonly string State=Path.Combine(Work,"state.txt");
    internal static readonly string Logs=Path.Combine(Root,"AC-Logs");
    internal static readonly string Catalog=Path.Combine(Root,@"ExternalCars\AssettoCorsa\Cars");
    static readonly string[] Names={"dinput8.dll","outrun-vr-host.exe"};
    static readonly string Game=Path.Combine(Root,"OR2006C2C.exe");
    internal static readonly string[] Slots={"Dino 246 GTS","365 GTS/4 Daytona","F50","360 Spider","F355 Spider",
        "575 Superamerica","Testarossa","288 GTO","328 GTS","250 GTO","512 BB","F40","550 Barchetta",
        "F430 Coupe","Enzo / FX","F430 Spider"};
    internal static string Slot(int index) { return (index==15?28:index).ToString(System.Globalization.CultureInfo.InvariantCulture); }
    static void Require(bool valid,string why) { if(!valid)throw new InvalidOperationException(why); }

    [StructLayout(LayoutKind.Sequential)]
    struct Info { public uint Attr,CL,CH,AL,AH,WL,WH,Volume,SH,SL,Links,IndexH,IndexL; }
    [DllImport("kernel32.dll",CharSet=CharSet.Unicode,SetLastError=true)]
    static extern SafeFileHandle CreateFileW(string name,uint access,uint share,IntPtr sa,uint creation,uint flags,IntPtr tmpl);
    [DllImport("kernel32.dll",SetLastError=true)]
    static extern bool GetFileInformationByHandle(SafeFileHandle h,out Info info);
    [DllImport("kernel32.dll",CharSet=CharSet.Unicode,SetLastError=true)]
    static extern uint GetFinalPathNameByHandleW(SafeFileHandle h,StringBuilder name,uint len,uint flags);

    static bool Exists(string path) {
        try { File.GetAttributes(path); return true; }
        catch(FileNotFoundException){return false;}
        catch(DirectoryNotFoundException){return false;}
    }
    static string Safe(string path,bool dir) {
        Require(path.Length<260,"경로가 너무 깁니다: "+path);
        var a=File.GetAttributes(path);
        Require(((a&FileAttributes.Directory)!=0)==dir && (a&FileAttributes.ReparsePoint)==0,"링크 또는 잘못된 경로: "+path);
        using(var h=CreateFileW(path,0,7,IntPtr.Zero,3,0x02200000,IntPtr.Zero)){
            Info i;
            if(h.IsInvalid || !GetFileInformationByHandle(h,out i) || (i.Attr&0x400)!=0 || (!dir && i.Links!=1))
                throw new IOException("연결된 파일 또는 열 수 없는 경로: "+path);
            if(path==Root){
                var b=new StringBuilder(1024);
                var n=GetFinalPathNameByHandleW(h,b,1024,0);
                Require(n>0 && n<1024 && String.Equals(b.ToString(),@"\\?\"+path,StringComparison.OrdinalIgnoreCase),
                    "가상 경로나 별칭이 아닌 실제 게임 사본 폴더에서 여세요.");
            }
        }
        return path;
    }
    internal static void GuardRoot() {
        Require(!Root.StartsWith(@"\\",StringComparison.Ordinal) && Root.Length<200 &&
            !String.Equals(Path.GetFileName(Root),"OutRun_vr",StringComparison.OrdinalIgnoreCase),
            "원본 폴더에서는 실행할 수 없습니다. 테스트 사본(예: OutRun_vr_1)으로 옮겨 주세요.");
        for(string p=Root;!String.IsNullOrEmpty(p);p=Path.GetDirectoryName(p)) Safe(p,true);
        Require(Exists(Game),"OR2006C2C.exe 옆에 압축을 풀어 주세요. 압축 파일 안이나 하위 폴더에서는 실행할 수 없습니다.");
        Require(Hash(Game)==Build.Game,"지원하는 v0.03 게임 실행 파일이 아닙니다. 원본 EXE를 수정하지 마세요.");
        Require(new FileInfo(Safe(Path.Combine(Root,"OutRun2006Tweaks.ini"),false)).Length>0,"설정 파일이 비었습니다.");
    }
    static string Folder(string path) {
        if(!Exists(path)) Directory.CreateDirectory(path);
        return Safe(path,true);
    }
    static string Hash(string path) {
        using(var f=File.OpenRead(Safe(path,false))){
            Require(f.Length>0 && f.Length<=134217728,"파일 크기를 확인하세요: "+path);
            using(var sha=SHA256.Create())return BitConverter.ToString(sha.ComputeHash(f)).Replace("-","").ToLowerInvariant();
        }
    }
    static string[] Pair(string dir){return Names.Select(n=>Hash(Path.Combine(dir,n))).ToArray();}
    static bool Approved(string[] p){return Build.Allowed.Any(candidate=>candidate.SequenceEqual(p));}
    static bool Running(string name){
        var found=Process.GetProcessesByName(name);
        foreach(var p in found)p.Dispose();
        return found.Length!=0;
    }
    static void Idle(){
        foreach(string name in new[]{"OR2006C2C","outrun-vr-host"})
            Require(!Running(name),"실행 중인 "+name+".exe를 종료한 뒤 다시 시도하세요.");
    }
    static string[] VerifyBackup() {
        Safe(Backup,true);
        var original=Pair(Backup);
        Require(Approved(original),"백업의 DLL과 호스트가 올바른 버전 쌍이 아닙니다. 백업을 보관하세요.");
        return original;
    }
    static void WriteNew(string path,byte[] data){
        using(var f=new FileStream(path,FileMode.CreateNew,FileAccess.Write,FileShare.None)) {
            f.Write(data,0,data.Length);f.Flush(true);
        }
    }
    static string Temp(string dir){return Path.Combine(dir,"ac-"+Guid.NewGuid().ToString("N")+".tmp");}
    static void RemoveTemp(string path){try{if(Exists(path))File.Delete(Safe(path,false));}catch(IOException){}catch(UnauthorizedAccessException){}}
    static byte[] Payload(int i) {
        using(var stream=Assembly.GetExecutingAssembly().GetManifestResourceStream("payload"+i)){
            Require(stream!=null && stream.Length>0 && stream.Length<=134217728,"내장 실행 파일을 확인할 수 없습니다.");
            using(var ms=new MemoryStream()){stream.CopyTo(ms);return ms.ToArray();}
        }
    }
    static void Replace(string dest,byte[] data,string expected) {
        string tmp=Temp(Work);
        try {
            WriteNew(tmp,data);
            Require(Hash(tmp)==expected,"임시 파일 검증 실패. 설치하지 않았습니다.");
            Safe(dest,false);
            File.Replace(tmp,dest,null);
            Require(Hash(dest)==expected,"교체 파일 검증 실패: "+dest);
        } finally {RemoveTemp(tmp);}
    }
    static string Receipt(string[] prev,string[] target,string sha) {
        return "OutRun-AC-v1\n"+String.Join("\n",prev)+"\n"+String.Join("\n",target)+"\n"+sha+"\n";
    }
    static string Receipt(string[] prev) {
        return Receipt(prev,Build.Pair,Build.Source);
    }
    static bool MatchesState(string expected){
        if(new FileInfo(Safe(State,false)).Length!=expected.Length)return false;
        return File.ReadAllBytes(State).SequenceEqual(Encoding.ASCII.GetBytes(expected));
    }
    // Never match hashes across releases. The original pair, both payload
    // hashes and source SHA must match a single, byte-exact earlier receipt.
    static void UpgradeKnown(Options o,string[] live){
        if(o.Verb=="--check" || !Exists(State) || !Exists(Backup))return;
        string[] prev=VerifyBackup();
        var release=Build.Previous.FirstOrDefault(r=>MatchesState(Receipt(prev,r.Pair,r.Source)));
        if(release==null)return; // Initialize still requires the exact current receipt.
        string old=Receipt(prev,release.Pair,release.Source);
        bool intact=live.SequenceEqual(prev) || live.SequenceEqual(release.Pair);
        bool torn=Enumerable.Range(0,2).All(i=>live[i]==prev[i] || live[i]==release.Pair[i]);
        Require(intact || (torn && o.Verb=="--restore"),
            "기존 DLL과 호스트의 버전이 다릅니다. 실행을 중단하고 이전 버전 복원을 확인하세요.");
        Idle();
        Note(o,"MIGRATE_BEGIN from="+release.Source+" to="+Build.Source+" original="+String.Join(" ",prev));
        // First return to the original, which is valid under either receipt.
        // Hold only the known previous payload in memory for undo if the host
        // is locked or the atomic receipt rename fails. Never rewrite backup.
        var undo=new byte[2][];
        for(int i=0;i<2;i++)
            if(live[i]!=prev[i])undo[i]=File.ReadAllBytes(Safe(Path.Combine(Root,Names[i]),false));
        string temp=Temp(Work);
        try {
            WriteNew(temp,Encoding.ASCII.GetBytes(Receipt(prev)));
            Require(MatchesState(old),"업그레이드 중 설치 기록이 변경되었습니다.");
            if(!live.SequenceEqual(prev))ChangePair(prev,false,live);
            Require(MatchesState(old) && VerifyBackup().SequenceEqual(prev) && Pair(Root).SequenceEqual(prev),
                "업그레이드 중 기존 파일이 변경되었습니다. 백업을 보관하세요.");
            File.Replace(temp,State,null);
        } catch(Exception failure){
            try {
                var current=Pair(Root);
                Require(MatchesState(old) && VerifyBackup().SequenceEqual(prev) &&
                    Enumerable.Range(0,2).All(i=>current[i]==live[i] || current[i]==prev[i]),
                    "설치 기록이나 파일이 외부에서 변경됐습니다.");
                for(int i=0;i<2;i++){
                    if(current[i]==live[i])continue;
                    string file=Path.Combine(Root,Names[i]);
                    Require(Hash(file)==prev[i],"업그레이드 도중 파일이 변경됐습니다.");
                    Replace(file,undo[i],live[i]);
                }
                Require(Pair(Root).SequenceEqual(live),"업그레이드 전 파일 복구 실패");
            } catch(Exception rollback) {
                throw new IOException("게임을 실행하지 말고 백업을 보관하세요. 이전 버전 복원을 확인하세요. "+
                    rollback.Message+" / "+failure.Message);
            }
            Note(o,"MIGRATE_ROLLED_BACK from="+release.Source);
            throw;
        } finally {RemoveTemp(temp);}
        Array.Copy(prev,live,2);
        Note(o,"MIGRATE_READY from="+release.Source+" to="+Build.Source+" original backup retained");
    }
    static string[] Initialize(string[] live,bool install) {
        if(!Exists(Backup)){
            Require(install && Approved(live) && !Exists(State),"지원하는 두 파일이 일치하지 않거나 백업이 없습니다. 다른 빌드와 섞지 마세요.");
            // Publish a complete pair in one rename, never rely on a half-written backup.
            // Keep the full GUID, but fit the staged host under MAX_PATH even
            // at the largest allowed root: 199 + 12 + 1 + 27 + 1 + 18 = 258.
            string token=Convert.ToBase64String(Guid.NewGuid().ToByteArray())
                .TrimEnd('=').Replace('+','-').Replace('/','_');
            string stage=Path.Combine(Work,"b"+token+".tmp");
            Require(!Exists(stage),"다른 백업 임시 폴더가 있습니다. 다시 시도하세요.");
            Folder(stage);
            for(int i=0;i<2;i++)File.Copy(Safe(Path.Combine(Root,Names[i]),false),Path.Combine(stage,Names[i]),false);
            Require(Pair(stage).SequenceEqual(live),"기존 파일이 백업 중 변경되었습니다.");
            Directory.Move(stage,Backup);
        }
        string[] prev=VerifyBackup();
        if(!Exists(State)){
            Require(install && live.SequenceEqual(prev),"복구 정보가 없습니다. 백업을 보관하세요.");
            string temp=Temp(Work);
            try {WriteNew(temp,Encoding.ASCII.GetBytes(Receipt(prev)));File.Move(temp,State);}
            finally {RemoveTemp(temp);}
        }
        Require(MatchesState(Receipt(prev)),"설치 기록이 다릅니다. 백업과 설치 기록을 보관하고 해당 버전 관리자로 복원하세요.");
        return prev;
    }
    static void ChangePair(string[] prev,bool install,string[] live) {
        var target=install?Build.Pair:prev;
        for(int i=0;i<2;i++){
            if(live[i]==target[i])continue;
            string p=Path.Combine(Root,Names[i]);
            Require(Hash(p)==live[i],"교체 중 파일이 변경되었습니다. 다른 프로그램을 닫고 다시 시도하세요.");
            Replace(p,install?Payload(i):File.ReadAllBytes(Safe(Path.Combine(Backup,Names[i]),false)),target[i]);
        }
        Require(Pair(Root).SequenceEqual(target),"설치 검증 실패");
    }
    // A refusal before the swap never rewrites either live file. A torn, but
    // fully recognized pair may only be repaired via the explicit Restore action.
    static void Patch(Options o) {
        string verb=o.Verb;
        bool install=verb=="--install" || verb=="--launch";
        var live=Pair(Root);
        UpgradeKnown(o,live);
        var prev=Initialize(live,install);
        if(verb=="--check"){
            Require(live.SequenceEqual(Build.Pair),"아직 설치되지 않았거나 실행 파일 쌍이 다릅니다.");
            return;
        }
        bool before=live.SequenceEqual(prev),after=live.SequenceEqual(Build.Pair);
        if((install&&after)||(!install&&before))return;
        bool known=Enumerable.Range(0,2).All(i=>live[i]==prev[i] || live[i]==Build.Pair[i]);
        Require(known && (!install || before),"파일이 일치하지 않습니다. 섞인 버전은 실행하지 않습니다. 백업 상태를 확인하세요.");
        Idle();
        try {ChangePair(prev,install,live);}
        catch(Exception original) {
            try {
                var current=Pair(Root);
                Require(Enumerable.Range(0,2).All(i=>current[i]==prev[i] || current[i]==Build.Pair[i]),"파일이 외부에서 변경됐습니다.");
                if(install && !current.SequenceEqual(prev))ChangePair(prev,false,current);
                // A failed restore can replace the DLL before a locked host
                // refuses the swap. Rebuild only an intact pre-restore pair,
                // never a torn input. ChangePair checks both embedded hashes.
                if(!install && after && !current.SequenceEqual(Build.Pair))
                    ChangePair(prev,true,current);
            } catch(Exception undo) {
                throw new IOException("백업을 보관하세요. 게임을 실행하지 말고 '이전 버전 복원'을 누르세요. "+undo.Message+" / "+original.Message);
            }
            throw;
        }
    }
    internal static string CatalogRoot(bool create){
        string p=Root;
        foreach(string name in new[]{"ExternalCars","AssettoCorsa","Cars"}){
            p=Path.Combine(p,name);
            if(!create && !Exists(p))return null;
            if(create)Folder(p);else Safe(p,true);
        }
        return p;
    }
    static bool Leaf(string name,bool skin) {
        return name!=null && Regex.IsMatch(name,skin?@"\A[A-Za-z0-9_-](?:[A-Za-z0-9_. -]{0,94}[A-Za-z0-9_-])?\z":@"\A[A-Za-z0-9_-]{1,96}\z") &&
            !Regex.IsMatch(name,@"\A(con|prn|aux|nul|com[0-9]|lpt[0-9])(?: *\.|\z)",RegexOptions.IgnoreCase|RegexOptions.CultureInvariant) &&
            (skin || !String.Equals(name,"collider",StringComparison.OrdinalIgnoreCase));
    }
    static string[] Choices(string folder,bool skin){
        if(folder==null||!Exists(folder))return new string[0];
        var entries=Directory.EnumerateFileSystemEntries(Safe(folder,true)).Take(4097).ToArray();
        Require(entries.Length<=4096,"차량 또는 스킨 폴더에 항목이 너무 많습니다.");
        var result=new List<string>();
        foreach(var item in entries.GroupBy(x=>Path.GetFileName(x),StringComparer.OrdinalIgnoreCase)){
            if(item.Count()!=1 || !Leaf(item.Key,skin))continue;
            try { Safe(item.First(),true);result.Add(item.Key); }
            catch(InvalidOperationException){}catch(IOException){}catch(UnauthorizedAccessException){}
        }
        return result.OrderBy(x=>x,StringComparer.OrdinalIgnoreCase).ToArray();
    }
    internal static string[] Cars(){return Choices(CatalogRoot(false),false);}
    internal static string[] Skins(string car){
        Require(Leaf(car,false),"올바른 차량 폴더를 선택하세요.");
        var catalog=CatalogRoot(false);
        Require(catalog!=null,"차량 폴더가 없습니다.");
        return Choices(Path.Combine(Safe(Path.Combine(catalog,car),true),"skins"),true);
    }
    // Match the existing production reader's file signature. The manager
    // checks just ten bytes; an Int64 length is not an allocation request.
    // Only the runtime can select packed LODs and validate the entire model.
    static bool ProbeModel(string path,Options o,out string why){
        string name=Path.GetFileName(path);
        why=name+": KN5_OPEN";
        try {
            using(var file=File.OpenRead(Safe(path,false))){
                long bytes=file.Length;
                string label=name+" ("+bytes+" 바이트)";
                if(bytes<36)why=label+": KN5_TRUNCATED · 파일이 너무 짧습니다.";
                else using(var r=new BinaryReader(file)){
                    if(Encoding.ASCII.GetString(r.ReadBytes(6))!="sc6969")
                        why=label+": KN5_SIGNATURE · 원본 KN5 헤더를 확인하세요.";
                    else{
                        var version=r.ReadUInt32();
                        if(version==5 || version==6){
                            Note(o,"KN5_HEADER_OK file="+name+" bytes="+bytes+" version="+version+"; runtime validation pending");
                            return true;
                        }
                        why=label+": KN5_VERSION · v"+version+"은 지원하지 않습니다 (v5/6 필요).";
                    }
                }
            }
        } catch(IOException ex){why+=" · "+ex.Message;}
          catch(InvalidOperationException ex){why+=" · "+ex.Message;}
          catch(UnauthorizedAccessException ex){why+=" · "+ex.Message;}
        return false;
    }
    static string LooseModel(string raw,string car) {
        var path=Path.Combine(raw,"lods.ini");
        if(!Exists(path))return car+".kn5";
        string config;
        using(var f=File.OpenRead(Safe(path,false))){
            Require(f.Length<=65536,"lods.ini 파일 크기를 확인하세요.");
            using(var reader=new BinaryReader(f)){
                var bytes=reader.ReadBytes((int)f.Length);
                int i=bytes.Length>=3 && bytes[0]==0xef && bytes[1]==0xbb && bytes[2]==0xbf ? 3 : 0;
                config=Encoding.ASCII.GetString(bytes,i,bytes.Length-i);
            }
        }
        if(config.Trim(' ','\t','\r','\n').Length==0)return car+".kn5";
        const string bad="lods.ini의 [LOD_0] FILE 항목을 확인하세요.";
        string selected=null;
        bool found=false,active=false;
        foreach(string rawLine in config.Split('\n')){
            string line=rawLine.Split(new[]{";","//"},StringSplitOptions.None)[0].Trim(' ','\t','\r');
            if(line.Length==0 || line[0]=='#')continue;
            if(line[0]=='['){
                Require(line.Length>=2 && line.EndsWith("]",StringComparison.Ordinal),bad);
                active=String.Equals(line.Substring(1,line.Length-2).Trim(),"LOD_0",StringComparison.OrdinalIgnoreCase);
                if(active){Require(!found,bad);found=true;}
            }else if(active){
                int eq=line.IndexOf('=');
                Require(eq>0,bad);
                if(!String.Equals(line.Substring(0,eq).Trim(),"FILE",StringComparison.OrdinalIgnoreCase))continue;
                Require(selected==null,bad);
                selected=line.Substring(eq+1).Trim();
            }
        }
        Require(selected!=null && selected.Length<=128 &&
            Regex.IsMatch(selected,@"\A[A-Za-z0-9_() -][A-Za-z0-9_.() -]*\.kn5\z",RegexOptions.IgnoreCase|RegexOptions.CultureInvariant) &&
            !String.Equals(selected,"collider.kn5",StringComparison.OrdinalIgnoreCase),bad);
        return selected;
    }
    static void CheckModel(Options o) {
        Require(Enumerable.Range(0,Slots.Length).Any(n=>Slot(n)==o.Id),"지원하는 차량 번호를 선택하세요.");
        Require(Leaf(o.Car,false) && Cars().Contains(o.Car),"차량 폴더를 확인하세요. 이름은 영문, 숫자, 밑줄, 하이픈만 가능합니다.");
        if(o.Skin!=null){
            Require(Leaf(o.Skin,true)&&Skins(o.Car).Contains(o.Skin),"해당 차량의 스킨을 다시 선택하세요.");
            // Match Kn5Source::SafeLeaf without hiding entries or changing the selected skin.
            int dot=o.Skin.IndexOf('.');
            Require(dot<=0||o.Skin[dot-1]!=' ',"KN5_SKIN_NAME_INVALID · 스킨 폴더 이름의 첫 점(.) 바로 앞에 공백이 있습니다. 다른 스킨이나 KN5 기본 외형을 선택하세요.");
        }
        string folder=Safe(Path.Combine(Catalog,o.Car),true);
        var models=Directory.EnumerateFiles(folder,"*.kn5").Where(f=>String.Equals(Path.GetExtension(f),".kn5",StringComparison.OrdinalIgnoreCase) &&
            !String.Equals(Path.GetFileName(f),"collider.kn5",StringComparison.OrdinalIgnoreCase)).Take(257).ToArray();
        Require(models.Length>0 && models.Length<=256,"차체 KN5 파일이 차량 폴더 바로 아래에 있는지 확인하세요.");
        string raw=Path.Combine(folder,"data");
        bool loose=Exists(raw);
        string gauge=loose?Path.Combine(Safe(raw,true),"analog_instruments.ini"):Path.Combine(folder,"data.acd");
        Require(Exists(gauge),"계기판 파일을 찾지 못했습니다: "+gauge);
        var len=new FileInfo(Safe(gauge,false)).Length;
        Require(len>=(loose?1:8) && len<=(loose?65536:16777216),"계기판 데이터 크기를 확인하세요.");
        if(loose){
            string expected=LooseModel(raw,o.Car);
            models=models.Where(p=>String.Equals(Path.GetFileName(p),expected,StringComparison.OrdinalIgnoreCase)).ToArray();
            Require(models.Length==1,"선택된 차체 파일을 찾지 못했습니다: "+expected+" · lods.ini 또는 차량 폴더 이름을 확인하세요.");
        }
        string firstFailure=null;
        foreach(string model in models){
            string reason;
            if(ProbeModel(model,o,out reason))return;
            if(firstFailure==null)firstFailure=reason;
        }
        throw new InvalidOperationException(firstFailure??"KN5 파일을 확인하세요.");
    }

    internal sealed class Options {
        internal string Verb,Mode,Car,Id,Skin;
        internal bool Stock,Debug;
        internal static Options Parse(string[] args){
            var o=new Options{Verb=args[0]};
            if(o.Verb!="--launch"){
                Require(args.Length==1 && (o.Verb=="--install" || o.Verb=="--check" || o.Verb=="--restore"),"지원하지 않는 옵션입니다.");
                return o;
            }
            Require(args.Length>=2 && (args[1]=="2d"||args[1]=="vr"),"선택 가능한 모드: 2d, vr");
            o.Mode=args[1];
            var seen=new HashSet<string>();
            for(int i=2;i<args.Length;++i){
                string k=args[i];
                Require(seen.Add(k),"옵션이 중복되었습니다.");
                if(k=="--stock"){o.Stock=true;continue;}
                Require(++i<args.Length,"옵션 값이 필요합니다.");
                string v=args[i];
                switch(k){
                    case "--car":o.Car=v;break;
                    case "--slot":o.Id=v;break;
                    case "--skin":o.Skin=v;break;
                    case "--debug":Require(v=="on"||v=="off","로그 설정은 on 또는 off입니다.");o.Debug=v=="on";break;
                    default:throw new ArgumentException("알 수 없는 옵션입니다.");
                }
            }
            Require(o.Stock?o.Car==null&&o.Id==null&&o.Skin==null:o.Car!=null&&o.Id!=null,"차량과 번호를 함께 선택하세요.");
            return o;
        }
    }
    const string VrArgs=
        "-VR.Enabled=true -VR.HmdlessDebugMode=0 -VR.Stereo=true -VR.AutoLaunchHost=true "+
        "-FramerateLimit=0 -FramerateFastLoad=0 -FramerateInterpolation=true -FramerateUnlockExperimental=true "+
        "-VR.FrameCadenceMode=1 -VR.FrameCadenceTargetHz=0 -VR.DisableDesktopVsync=true -SkyGlowFactor=0 "+
        "-VR.PreferD3D9Ex=true -VR.DirectGpuOnly=true -VR.DisableDesktopDuplication=false "+
        "-Graphics.ReflectionUpdateRate=0.25 -Graphics.TransparencySupersampling=false -VR.TransparencySupersampling=false "+
        "-VR.Telemetry=false -VR.RivalDx11NativeRoute=false -VR.AutoRenderResolution=false -VR.RenderWidth=2496 "+
        "-VR.RenderHeight=2688 -VR.FollowGameResolution=false -VR.MirrorFitDesktop=true -VR.MirrorPreserveAspect=true "+
        "-VR.UnifiedEyeMenuSource=false -VR.AntiAliasing=2 -VR.Hud1080pReference=true -VR.HudResponsiveLayout=true "+
        "-VR.HudScale=0.55 -VR.MenuScale=0.75 -VR.CullingUnionFov=true -VR.CullingUnionMarginDegrees=8.0 "+
        "-VR.QuestCockpitV2Enabled=true -VR.QuestCockpitV2FullCar=true -VR.QuestCockpitV2HideDriver=true "+
        "-VR.QuestCockpitV2RawB0Camera=false -VR.QuestCockpitV2NativeSeatProfile=true -VR.QuestCockpitV2ApkNativeCamera=true "+
        "-VR.QuestCockpitV2GlassEnabled=false -VR.QuestCockpitV2GlassHidden=false -VR.QuestCockpitV2GlassReflectionOff=true "+
        "-VR.QuestCockpitV2SkyProbe=false -VR.QuestCockpitV2OccupantCorrection=true -VR.QuestCockpitV2OccupantLod0=false "+
        "-VR.QuestCockpitV2F0RenderScope=true -VR.CockpitFrameProbe=false -HudInspector=false";
    const string DesktopArgs="-VR.Enabled=false -VR.Stereo=false -VR.AutoLaunchHost=false -VR.AutoEnableWhenHostPresent=false -VR.DirectGpuOnly=false";
    static ProcessStartInfo StartInfo(Options o,bool host) {
        bool vr=o.Mode=="vr";
        var pi=new ProcessStartInfo{
            FileName=host?Path.Combine(Root,Names[1]):Game,WorkingDirectory=Root,UseShellExecute=false,
            CreateNoWindow=host,WindowStyle=host?ProcessWindowStyle.Hidden:ProcessWindowStyle.Normal
        };
        var e=pi.EnvironmentVariables;
        foreach(string k in e.Keys.Cast<string>().ToArray()){
            if(k.StartsWith("OUTRUN_VR_",StringComparison.OrdinalIgnoreCase) ||
               k.StartsWith("OUTRUN_AC_",StringComparison.OrdinalIgnoreCase) ||
               k.StartsWith("OUTRUN_EXT16_",StringComparison.OrdinalIgnoreCase))e.Remove(k);
        }
        e["OUTRUN_VR_LAUNCH"]=vr?"1":"0";
        e["OUTRUN_AC_MODE"]=vr?"VR":"2D";
        e["OUTRUN_VR_FORCE_DISABLED"]=vr?"0":"1";
        e["OUTRUN_VR_FILE_LOG"]=o.Debug?"1":"0";
        e["OUTRUN_VR_R23_PIXEL_PROBE"]="0";
        e["OUTRUN_VR_DIRECT_TRANSPORT"]=e["OUTRUN_VR_DIRECT_ONLY"]=vr?"1":"0";
        if(vr){
            e["OUTRUN_VR_HOST"]=Path.Combine(Root,Names[1]);
            e["OUTRUN_VR_ROOT"]=Root+"\\";
            e["OUTRUN_VR_DISABLE_DESKTOP_DUPLICATION"]="0";
            e["OUTRUN_VR_TARGET_REFRESH_HZ"]="0";
            e["OUTRUN_VR_RENDER_SCALE"]="1.0";
            e["OUTRUN_VR_CADENCE_MODE"]="1";
            e["OUTRUN_VR_CADENCE_TARGET_HZ"]="0";
            e["OUTRUN_VR_CADENCE_MAX_HZ"]="120";
            e["OUTRUN_VR_CADENCE_TIMEOUT_MS"]="35";
        }
        if(host)return pi;
        if(o.Debug)e["OUTRUN_AC_DEBUG"]="1";
        e["OUTRUN_VR_EXTERNAL_FIXED_FUNCTION_TEST"]="0";
        e["OUTRUN_VR_EXTERNAL_PBR_STEREO_TEST"]=o.Stock?"0":"1";
        if(!o.Stock){
            e["OUTRUN_AC_ALL_VIEWS"]="1";
            e["OUTRUN_VR_ASSETTO_KN5_TEST"]="1";
            e["OUTRUN_VR_ASSETTO_KN5_CAR"]=o.Car;
            e["OUTRUN_VR_ASSETTO_KN5_SLOT"]=o.Id;
            if(o.Skin!=null)e["OUTRUN_VR_ASSETTO_KN5_SKIN"]=o.Skin;
        }
        string log=o.Debug?"true":"false",selected=o.Stock?"false":"true";
        pi.Arguments=(vr?VrArgs:DesktopArgs)+" -VR.FileLogging="+log+" -VR.ExternalFerrariTest="+selected+
            " -VR.ExternalFerrariTestCarId="+(o.Stock?"2":o.Id)+" -VR.F50ExternalModel=false"+
            " -VR.ExternalFerrariNativeCallbackReplacement="+selected+" -VR.F50ExternalStabilize=false -VR.ExternalFerrariDiag="+log;
        return pi;
    }
    static void Note(Options o,string s) {
        if(!o.Debug)return;
        string path=Path.Combine(Work,"launch.log");
        if(Exists(path)){
            Safe(path,false);
            if(new FileInfo(path).Length>2097152)File.Move(path,Temp(Work)+".log");
        }
        File.AppendAllText(path,DateTime.UtcNow.ToString("o")+"  "+s+Environment.NewLine,Encoding.UTF8);
    }
    // Before D3DInit the launcher may be the only witness. Record a single
    // fixed-format refusal after GuardRoot, not paths, selections or ex.Message.
    static void PreflightStop(Options o,string stage,Exception ex) {
        if(!o.Debug || o.Verb!="--launch")return;
        try {
            Folder(Work);
            Note(o,"build="+Build.Source+" mode="+o.Mode+" STOP preflight="+stage+" error="+ex.GetType().Name);
        } catch(Exception){} // Bad or unwritable log: keep the original launch error.
    }
    [StructLayout(LayoutKind.Sequential)]
    struct ClientRect { public int Left,Top,Right,Bottom; }
    delegate bool WindowVisitor(IntPtr window,IntPtr param);
    [DllImport("user32.dll")]
    static extern bool EnumWindows(WindowVisitor visit,IntPtr param);
    [DllImport("user32.dll")]
    static extern uint GetWindowThreadProcessId(IntPtr window,out uint pid);
    [DllImport("user32.dll")]
    static extern bool IsWindowVisible(IntPtr window);
    [DllImport("user32.dll")]
    static extern bool GetClientRect(IntPtr window,out ClientRect rect);

    // Mirror vrhost/src/main.cpp::EnumGameWindows. A splash or error dialog
    // can be the main window even when the host is still waiting. Conversely,
    // the eligible game surface can be a second top-level window.
    static bool HostWindowReady(Process game){
        uint expected=(uint)game.Id;
        bool found=false;
        bool complete=EnumWindows(delegate(IntPtr window,IntPtr param){
            uint pid;ClientRect rect;
            if(!found && GetWindowThreadProcessId(window,out pid)!=0 && pid==expected &&
               IsWindowVisible(window) && GetClientRect(window,out rect) &&
               (long)rect.Right-rect.Left>=320 && (long)rect.Bottom-rect.Top>=200)
                found=true;
            return true;
        },IntPtr.Zero);
        return complete && found;
    }
    // The prewarmed OpenXR host waits indefinitely for a game HWND. Keep the
    // original Process.Start handles through the startup gate, never reopen by PID.
    static bool EarlyExit(Process game,Process host,out bool pending){
        pending=false;
        var age=Stopwatch.StartNew();
        if(game.WaitForExit(700))return true;
        if(host==null)return false;
        // Some failed loads die just after the old 700 ms preflight. No window
        // alone is not a failure: preserve slow but living games and their hosts.
        while(age.ElapsedMilliseconds<2500 && !host.HasExited){
            game.Refresh();
            if(game.HasExited)return true;
            if(HostWindowReady(game))return game.HasExited;
            if(game.WaitForExit(50))return true;
        }
        pending=true;
        return game.HasExited;
    }
    static bool AbortPrewarm(Process host,Process game){
        if(host==null || (game!=null && !game.HasExited))return false;
        // Let a host that already noticed the failed launch unwind normally.
        // A racing replacement game vetoes cleanup; no named process is targeted.
        if(host.WaitForExit(350) || Running("OR2006C2C"))return false;
        try {host.Kill();}
        catch(Exception){if(!host.WaitForExit(200))throw;}
        Require(host.WaitForExit(1500),"VR 호스트 종료를 확인하지 못했습니다.");
        return true;
    }
    // Hand off the original handles only while the prewarmed host is waiting
    // for a window. No elapsed-time threshold is proof that a live game failed.
    // The foreground worker survives the GUI/CLI closing, without holding the
    // installer mutex. Only a host-eligible window ends ownership.
    static void WatchPending(Options o,Process game,Process host){
        var watch=new Thread(delegate(){
            try {
                while(!host.HasExited){
                    if(game.WaitForExit(100))break;
                    game.Refresh();
                    if(HostWindowReady(game)&&!game.HasExited)return;
                }
                if(game.HasExited && AbortPrewarm(host,game))
                    Note(o,"aborted prewarm host pid="+host.Id+" after delayed no-window exit code="+game.ExitCode);
            } catch(Exception ex){
                try {Note(o,"prewarm watch stopped: "+ex.Message);}catch(Exception){}
            } finally {
                game.Dispose();
                host.Dispose();
            }
        });
        watch.IsBackground=false;
        watch.Start();
    }
    static string Start(Options o){
        Idle();
        Process host=null,game=null;
        try {
            if(o.Mode=="vr"){
                host=Process.Start(StartInfo(o,true));
                Require(host!=null,"VR 호스트를 실행할 수 없습니다.");
                Note(o,"host START pid="+host.Id);
                if(host.WaitForExit(700))throw new IOException("VR 호스트가 종료됐습니다. 헤드셋과 OpenXR 연결을 확인하세요. 코드 "+host.ExitCode);
            }
            game=Process.Start(StartInfo(o,false));
            Require(game!=null,"게임을 실행할 수 없습니다.");
            Note(o,"game START pid="+game.Id+" args="+game.StartInfo.Arguments);
            bool pending;
            if(EarlyExit(game,host,out pending))throw new IOException("게임이 시작 직후 종료됐습니다. 코드 "+game.ExitCode);
            if(host!=null && host.HasExited)throw new IOException("게임은 실행 중이지만 VR 호스트가 종료됐습니다. 코드 "+host.ExitCode);
            Note(o,"processes alive after startup check; model / XR visibility not inferred");
            if(pending && host!=null){
                WatchPending(o,game,host);
                game=null;host=null; // only the watcher may dispose the original handles now
            }
            return (o.Mode=="vr"?"VR 호스트와 게임 프로세스를 확인했습니다. ":"2D 게임 프로세스를 확인했습니다. ")+
                (o.Stock?"순정 외형입니다.":"게임에서 "+Slots[o.Id=="28"?15:Int32.Parse(o.Id)]+"을 선택하세요. 모델 표시 여부는 아직 확인되지 않았습니다.");
        } catch(Exception original){
            try {
                if(AbortPrewarm(host,game))
                    Note(o,"aborted prewarm host pid="+host.Id+" after failed game startup code="+(game==null?"missing":game.ExitCode.ToString()));
            } catch(Exception cleanup){
                throw new IOException(original.Message+" / VR 호스트 정리: "+cleanup.Message,original);
            }
            throw;
        } finally {
            if(game!=null)game.Dispose();
            if(host!=null)host.Dispose();
        }
    }
    internal static string Run(Options o){
        using(var mutex=new Mutex(false,@"Local\OutRun_AC_Portable_Manager_1")){
            bool locked;
            try {locked=mutex.WaitOne(0);}catch(AbandonedMutexException){locked=true;}
            Require(locked,"다른 관리자가 작업 중입니다. 잠시 뒤 다시 시도하세요.");
            try {
                GuardRoot();
                try {if(o.Verb!="--check")Idle();}
                catch(Exception ex){PreflightStop(o,"IDLE",ex);throw;}
                if(o.Verb=="--check")Safe(Work,true);else Folder(Work);
                try {if(o.Debug)Folder(Logs);}
                catch(Exception ex){PreflightStop(o,"AC_LOG_DIRECTORY",ex);throw;}
                Note(o,"build="+Build.Source+" mode="+o.Mode+" stock="+o.Stock+" car="+o.Car+
                     " slot="+o.Id+" slot_kind=menu skin="+o.Skin+" debug=on");
                try {
                    if(o.Verb=="--launch"&&!o.Stock)CheckModel(o);
                    Patch(o);
                    if(o.Verb=="--restore"){
                        Note(o,"RESTORE_OK original backup retained");
                        return "처음 백업한 DLL과 호스트를 복원했습니다. 설정과 차량은 그대로입니다.";
                    }
                    Note(o,"pair verified: "+String.Join(" ",Build.Pair));
                    if(o.Verb=="--launch")return Start(o);
                    return "설치 파일 두 개와 백업을 확인했습니다.";
                } catch(Exception ex){try{Note(o,"STOP "+ex.Message);}catch(IOException){}throw;}
            } finally {mutex.ReleaseMutex();}
        }
    }
    internal static void Open(bool logs){
        GuardRoot();
        string folder=logs?Folder(Logs):CatalogRoot(true);
        using(var p=Process.Start(new ProcessStartInfo(Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.Windows),"explorer.exe"),
            "\""+folder+"\""){UseShellExecute=false})){}
    }
    [STAThread]
    static int Main(string[] args){
        bool cli=args.Length>0;
        try {
            if(cli){
                // WinExe has no console: setting Console.OutputEncoding calls SetConsoleOutputCP
                // and fails for a valid detached GUI process with redirected streams.
                Console.SetOut(new StreamWriter(Console.OpenStandardOutput(),new UTF8Encoding(false)){AutoFlush=true});
                Console.SetError(new StreamWriter(Console.OpenStandardError(),new UTF8Encoding(false)){AutoFlush=true});
                if(args.Length==1 && args[0]=="--verify-bundle"){
                    Require(Build.Banner.Length==0,"Not a distribution build");
                    using(var sha=SHA256.Create()){
                        for(int i=0;i<2;i++){
                            string digest=BitConverter.ToString(sha.ComputeHash(Payload(i))).Replace("-","").ToLowerInvariant();
                            Require(digest==Build.Pair[i],"Embedded payload hash mismatch");
                            Console.WriteLine(Names[i]+" "+digest);
                        }
                    }
                    Console.WriteLine("Source "+Build.Source);
                    return 0;
                }
                Console.WriteLine(Run(Options.Parse(args)));return 0;
            }
            Application.EnableVisualStyles();
            Application.SetCompatibleTextRenderingDefault(false);
            Application.SetUnhandledExceptionMode(UnhandledExceptionMode.ThrowException);
            using(var form=new Manager())Application.Run(form);
            return 0;
        } catch(Exception ex){
            if(cli){try{Console.Error.WriteLine(ex.Message);}catch(IOException){}}
            else MessageBox.Show(ex.Message,"OutRun AC",MessageBoxButtons.OK,MessageBoxIcon.Error);
            return 1;
        }
    }
}

internal sealed class Manager:Form {
    readonly ComboBox cars=new ComboBox(),slots=new ComboBox(),skins=new ComboBox();
    readonly CheckBox debug=new CheckBox(),stock=new CheckBox();
    readonly Label status=new Label();
    readonly Button flat=new Button(),headset=new Button();
    readonly Panel choices=new Panel();
    readonly System.Windows.Forms.Timer timer=new System.Windows.Forms.Timer();
    bool busy,loading,sourceMissing;
    int elapsed;
    string progress;
    Color ink=Color.FromArgb(21,43,67),accent=Color.FromArgb(10,87,157);
    T Add<T>(T c,string id,string text,int x,int y,int w,int h) where T:Control {
        c.Name=id;c.Text=text;c.SetBounds(x,y,w,h);choices.Controls.Add(c);return c;
    }
    Label Caption(string text,int x,int y,int width){
        var label=Add(new Label(),"",text,x,y,width,24);
        label.ForeColor=ink;return label;
    }
    Button Press(Button b,string id,string text,int x,int y,int w,int h,Action click){
        Add(b,id,text,x,y,w,h);
        b.FlatStyle=FlatStyle.Flat;b.FlatAppearance.BorderColor=Color.FromArgb(186,200,212);
        b.BackColor=Color.White;b.ForeColor=ink;
        b.Click+=(s,e)=>click();
        return b;
    }
    void Pick(ComboBox b,string name,int x,int y,int w){
        Add(b,name,"",x,y,w,32);b.DropDownStyle=ComboBoxStyle.DropDownList;b.DropDownWidth=520;
    }
    void Announce(string text,bool failure){
        status.ForeColor=failure?Color.FromArgb(153,40,19):ink;
        status.Text=text;
    }
    void Work(string label,Func<Action> action){
        if(busy)return;
        progress=label;elapsed=0;busy=true;choices.Enabled=false;timer.Start();Announce(label,false);
        ThreadPool.QueueUserWorkItem(delegate {
            Action done;
            try {done=action();}
            catch(Exception e){string why=e.Message;done=()=>Announce(why,true);}
            BeginInvoke((MethodInvoker)delegate{
                timer.Stop();busy=false;choices.Enabled=true;
                try{done();}catch(Exception e){Announce(e.Message,true);}
                EnablePlay();
            });
        });
    }
    void EnablePlay(){
        bool active=stock.Checked || (cars.SelectedIndex>=0 && skins.SelectedIndex>=0);
        flat.Enabled=headset.Enabled=active;
        cars.Enabled=slots.Enabled=!stock.Checked;
        skins.Enabled=!stock.Checked&&cars.SelectedIndex>=0&&(skins.Items.Count>1||skins.SelectedIndex<0);
    }
    void LoadSkins(string[] options,int index=0){
        skins.Items.Clear();skins.Items.Add("KN5 기본 외형");skins.Items.AddRange(options);skins.SelectedIndex=index;
    }
    void RefreshCars(){
        // Capture on the UI thread. The sorted indices can change while scanning.
        string chosen=cars.SelectedItem as string;
        string skin=skins.SelectedIndex>0?skins.SelectedItem as string:null;
        bool needCar=sourceMissing||chosen!=null,needSkin=chosen!=null&&skins.SelectedIndex<0;
        Work("게임 사본과 차량 폴더를 확인하는 중입니다.",()=>{
            Kit.GuardRoot();
            string[] list=Kit.Cars();
            string pick=needCar?list.FirstOrDefault(c=>c==chosen):list.FirstOrDefault();
            var choicesNow=pick==null?new string[0]:Kit.Skins(pick);
            int index=skin==null?0:Array.IndexOf(choicesNow,skin)+1;
            bool missingSkin=pick!=null&&(needSkin||(skin!=null&&index==0));
            return ()=>{
                sourceMissing=needCar&&pick==null;
                loading=true;
                try{cars.Items.Clear();cars.Items.AddRange(list);cars.SelectedItem=pick;LoadSkins(choicesNow,missingSkin?-1:index);}
                finally{loading=false;}
                if(sourceMissing){Announce("선택한 차량 폴더가 없습니다. 차량을 다시 선택하세요.",true);return;}
                if(missingSkin){Announce("선택한 스킨이 없습니다. 스킨이나 KN5 기본 외형을 선택하세요.",true);return;}
                Announce(pick==null?"차량 폴더를 열어 원본 AC 차량 폴더를 통째로 넣은 뒤 ‘새로 고침’을 누르세요.":
                    "차량 폴더 "+list.Length+"개 · 게임에서도 오른쪽에 고른 차량을 선택하세요. 주행 물리와 사운드는 유지됩니다.",false);
            };
        });
    }
    void Play(string mode){
        var o=new Kit.Options{Verb="--launch",Mode=mode,Stock=stock.Checked,Debug=debug.Checked};
        if(!o.Stock){
            o.Car=cars.SelectedItem as string;
            o.Id=Kit.Slot(slots.SelectedIndex);
            if(skins.SelectedIndex>0)o.Skin=skins.SelectedItem as string;
        }
        Work("파일 확인 및 백업 후 "+mode.ToUpperInvariant()+" 게임을 실행합니다.",()=>{
            string result=Kit.Run(o);return ()=>Announce(result,false);
        });
    }
    void Undo(){
        if(MessageBox.Show(this,"관리자를 처음 사용하기 전의 DLL과 VR 호스트로 복원할까요?\n기존 설정과 차량은 바꾸지 않습니다.",
            "이전 버전 복원",MessageBoxButtons.YesNo,MessageBoxIcon.Question,MessageBoxDefaultButton.Button2)!=DialogResult.Yes)return;
        var restore=new Kit.Options{Verb="--restore",Debug=debug.Checked};
        Work("백업을 확인하고 복원합니다.",()=>{
            string result=Kit.Run(restore);return ()=>Announce(result,false);
        });
    }
    void Folder(bool logs){
        Work("폴더를 여는 중입니다.",()=>{
            Kit.Open(logs);return ()=>Announce(logs?Kit.Logs:Kit.Catalog,false);
        });
    }
    internal Manager(){
        Text=Build.Banner+"OutRun 2006  |  AC 차량 관리자";
        StartPosition=FormStartPosition.CenterScreen;
        FormBorderStyle=FormBorderStyle.FixedDialog;MaximizeBox=false;
        AutoScaleMode=AutoScaleMode.None;
        Font=new Font("Malgun Gothic",10f,FontStyle.Regular);
        ClientSize=new Size(700,484);BackColor=Color.FromArgb(244,247,250);ForeColor=ink;
        choices.SetBounds(0,0,700,408);Controls.Add(choices);
        var title=Caption("AC 차량 교체",22,15,360);
        title.Font=new Font(Font.FontFamily,16f,FontStyle.Bold);title.Height=38;
        var version=Caption(Build.Banner+Build.Source.Substring(0,10),410,24,267);version.TextAlign=ContentAlignment.TopRight;
        Caption("원본 AC 차량 폴더",23,66,310);Caption("교체 대상 · 게임 메뉴 번호 (내부 ID 아님)",370,66,290);
        Pick(cars,"Cars",24,94,320);Pick(slots,"Slots",370,94,306);
        for(int i=0;i<Kit.Slots.Length;i++)slots.Items.Add(Kit.Slot(i).PadLeft(2,'0')+"    "+Kit.Slots[i]);
        slots.SelectedIndex=2;
        Press(new Button(),"Open","차량 폴더 열기",24,163,152,34,()=>Folder(false));
        Press(new Button(),"Reload","새로 고침",184,163,160,34,RefreshCars);
        Caption("스킨",370,136,300);Pick(skins,"Skins",370,164,306);LoadSkins(new string[0]);
        Add(stock,"Stock","순정 외형으로 비교",24,214,300,31);
        Add(debug,"Debug","상세 로그 켜기",370,214,280,31);
        Press(flat,"Play2D","2D 실행  ·  모니터",24,265,320,48,()=>Play("2d"));
        Press(headset,"PlayVR","VR 실행  ·  헤드셋",370,265,306,48,()=>Play("vr"));
        flat.BackColor=accent;flat.ForeColor=Color.White;flat.FlatAppearance.BorderSize=0;
        headset.BackColor=ink;headset.ForeColor=Color.White;headset.FlatAppearance.BorderSize=0;
        Caption("첫 실행 때 현재 버전을 백업합니다. 게임 종료 후 아래에서 복원할 수 있습니다.",24,326,650);
        Press(new Button(),"OpenLogs","로그 폴더",24,361,153,34,()=>Folder(true));
        Press(new Button(),"Restore","이전 버전 복원",492,361,184,34,Undo);
        status.SetBounds(24,412,652,66);status.UseMnemonic=false;status.AutoEllipsis=true;Controls.Add(status);
        cars.SelectedIndexChanged+=(s,e)=>{
            if(loading || busy || cars.SelectedIndex<0)return;
            string current=(string)cars.SelectedItem;
            sourceMissing=false;
            LoadSkins(new string[0],-1);
            Work("스킨을 확인합니다.",()=>{
                var list=Kit.Skins(current);
                return ()=>{LoadSkins(list);Announce("스킨 "+list.Length+"개 · 게임에서도 교체 대상을 선택하세요.",false);};
            });
        };
        skins.SelectedIndexChanged+=(s,e)=>{
            if(loading||busy||skins.SelectedIndex<0)return;
            EnablePlay();
            Announce("게임에서도 오른쪽에 고른 차량을 선택하세요.",false);
        };
        stock.CheckedChanged+=(s,e)=>EnablePlay();
        timer.Interval=1000;
        timer.Tick+=(s,e)=>{++elapsed;Announce(progress+"  ("+elapsed+"초)"+(elapsed>=15?"  디스크나 다른 프로그램의 응답을 기다리는 중입니다.":""),false);};
        Shown+=(s,e)=>RefreshCars();
        FormClosing+=(s,e)=>{if(busy&&e.CloseReason==CloseReason.UserClosing){e.Cancel=true;Announce("파일 작업이 끝나면 닫아 주세요.",true);}};
        FormClosed+=(s,e)=>timer.Dispose();
    }
}
