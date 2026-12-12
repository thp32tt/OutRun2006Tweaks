#Requires -Version 5.1
$ErrorActionPreference='Stop'
$root='I:\game\OutRun_vr_1'
$stock='I:\game\OutRun_vr'
$kit=Join-Path $root 'AC-KIT-07276ab'
$sha='07276ab33fbf7dd5c3164991bb35152169597259'
$pins=[ordered]@{
 'OR2006C2C.exe'='68ceb386829066f8455b9d027320af962584321f3e2e8a79c72841495a6134c3'
 'dinput8.dll'='5d3c4fa550f3589323d1bddf65f475915f97b1bcdd3904ba50df865e002b7443'
 'outrun-vr-host.exe'='8c7e574214eb39a11db906e97465da77e69402bc7aeaeb835bc8e732ad3d661f'
}
$knownIni='630fc782a7b99666bc6f62ee0c791f160bddb6b1a879ef97f39f38763ac77358'
$knownQA='5b80b94faf255b6f1c99c0c33b5e003be695f0a1ed37709ffccd954a9b8eb807'
$marker=Join-Path $root '.ferrari16-isolated.json'
$installer=Join-Path $kit 'INSTALL-FERRARI16-ISOLATED.ps1'
$manager=Join-Path $root 'MANAGE-ASSETTO-CARS.ps1'
$ini='OutRun2006Tweaks.ini'
$runtime=@('dinput8.dll','outrun-vr-host.exe')
$log=$null
function Note([string]$s) {
    Write-Host $s
    if ($log) { $log.WriteLine(('{0:HH:mm:ss} {1}' -f [DateTime]::Now,$s)) }
}
function SafePath([string]$p,[bool]$dir) {
    $entry=Get-Item -LiteralPath $p -Force
    if($entry.PSIsContainer -ne $dir) { throw "Expected a different file type: $p" }
    $part=[IO.Path]::GetFullPath($p)
    for($i=0;$i -lt 16 -and $part;$i++) {
        if([IO.File]::GetAttributes($part) -band [IO.FileAttributes]::ReparsePoint) {
            throw "Refusing a link or junction: $part"
        }
        $part=[IO.Path]::GetDirectoryName($part)
    }
    if($part){throw "Unexpected path: $p"}
}
function Checksum([string]$p) {
    SafePath $p $false
    [AcDirectIdentity]::Check($p,$false) | Out-Null
    $h=[Security.Cryptography.SHA256]::Create()
    $strm=[IO.File]::OpenRead($p)
    try { return [BitConverter]::ToString($h.ComputeHash($strm)).Replace('-','').ToLowerInvariant() }
    finally { $strm.Dispose(); $h.Dispose() }
}
function MatchFile([string]$p,[string]$expected) {
    if((Checksum $p) -cne $expected) { throw "Unexpected SHA256 for $p. No mixed builds allowed." }
}
function Receipt {
    MatchFile (Join-Path $root 'OR2006C2C.exe') $pins['OR2006C2C.exe']
    foreach($name in $runtime){ MatchFile (Join-Path $root $name) $qa.ContentSha256.("PAYLOAD/"+$name) }
    foreach($name in $launchers){ MatchFile (Join-Path $root $name) $qa.ContentSha256.("LAUNCHERS/"+$name) }
    $mh=Checksum $marker
    $m=Get-Content -LiteralPath $marker -Raw -Encoding UTF8 | ConvertFrom-Json
    if($m.Schema -ne 1 -or $m.Purpose -cne 'FERRARI16_ISOLATED_V003_TEST_COPY' -or
       $m.TestRoot -ne $root -or $m.SourceRoot -ne $stock -or $m.Proof -cne 'MANUAL_COPY_VERIFIED_07276ab') {
        throw 'Unknown manual copy marker; no changes made.'
    }
    foreach($name in $pins.Keys){ if($m.OriginalHashes.$name -cne $pins[$name]){ throw "Bad marker for $name" } }
    $dirs=@(Get-ChildItem -LiteralPath $root -Filter 'FERRARI16_BACKUP_*' -Directory -Force)
    if($dirs.Count -ne 1){ throw 'Expected one verified backup. Keep the original backup folder.' }
    $backupDir=$dirs[0].FullName
    SafePath $backupDir $true
    $fp=Join-Path $backupDir 'manifest.json'
    $null=Checksum $fp
    $b=Get-Content -LiteralPath $fp -Raw -Encoding UTF8 | ConvertFrom-Json
    if($b.SourceSha -cne $sha -or $b.MarkerSha256 -cne $mh -or
       $b.OriginalDll -cne $pins['dinput8.dll'] -or $b.OriginalHost -cne $pins['outrun-vr-host.exe']) {
        throw 'Wrong backup receipt. Do not reinstall on top of this copy.'
    }
    foreach($name in $runtime){ MatchFile (Join-Path $backupDir $name) $pins[$name] }
    # Real production receipt and executable validation; this never launches the game.
    $stockPlan=(& $manager -Stock | ConvertFrom-Json)
    if($stockPlan.Checked -cne 'FILES_ONLY' -or !$stockPlan.Stock){throw 'Manager verification failed.'}
}
try {
    if([IO.Path]::GetFullPath($PSScriptRoot) -ne $kit){throw "Run only from $root"}
    SafePath $kit $true
    SafePath $root $true
    SafePath $stock $true
    $logfile=Join-Path $kit ('AC-'+[guid]::NewGuid().ToString('N').Substring(0,8)+'.log')
    $log=[IO.StreamWriter]::new([IO.File]::Open($logfile,[IO.FileMode]::CreateNew,[IO.FileAccess]::Write,[IO.FileShare]::Read))
    $log.AutoFlush=$true
    Note "Log: $logfile"
    Note '[1/5] Checking distinct physical folders and file links...'
    Add-Type -TypeDefinition @'
using System;
using System.IO;
using System.Runtime.InteropServices;
using Microsoft.Win32.SafeHandles;
public static class AcDirectIdentity {
 [StructLayout(LayoutKind.Sequential)]
 struct FileInfo { public uint Attributes,CL,CH,AL,AH,WL,WH,Volume,SH,SL,Links,IndexH,IndexL; }
 [DllImport("kernel32.dll",CharSet=CharSet.Unicode,SetLastError=true)]
 static extern SafeFileHandle CreateFileW(string name,uint access,uint share,IntPtr sa,uint creation,uint flags,IntPtr tmpl);
 [DllImport("kernel32.dll",SetLastError=true)]
 static extern bool GetFileInformationByHandle(SafeFileHandle file,out FileInfo info);
 public static string Check(string path,bool dir) {
  using(var file=CreateFileW(path,0,7,IntPtr.Zero,3,0x02200000,IntPtr.Zero)) {
   FileInfo info;
   if(file.IsInvalid || !GetFileInformationByHandle(file,out info))
    throw new IOException("Cannot identify file: "+path);
   if((info.Attributes&0x400)!=0 || (!dir && info.Links!=1))
    throw new IOException("Refusing a link: "+path);
   return info.Volume+":"+info.IndexH+":"+info.IndexL;
  }
 }
}
'@
    if([AcDirectIdentity]::Check($root,$true) -eq [AcDirectIdentity]::Check($stock,$true)) {
        throw 'Refusing to modify the original game folder.'
    }
    Note '[2/5] Checking pinned 07276ab package and installer...'
    $qaPath=Join-Path $kit 'QA.json'
    MatchFile $qaPath $knownQA
    $qa=Get-Content -LiteralPath $qaPath -Raw -Encoding UTF8 | ConvertFrom-Json
    if($qa.BuildSourceSha -cne $sha){throw 'AC package identity mismatch.'}
    $launchers=@()
    foreach($entry in $qa.ContentSha256.PSObject.Properties) {
        MatchFile (Join-Path $kit $entry.Name) $entry.Value
        if($entry.Name.StartsWith('LAUNCHERS/')){ $launchers+=($entry.Name.Substring(10)) }
    }
    if($launchers.Count -ne 8){throw 'Wrong launcher set.'}
    Note '[3/5] Checking game and host state...'
    if(@(Get-Process -Name 'OR2006C2C','outrun-vr-host' -ErrorAction SilentlyContinue).Count) {
        throw 'Close OutRun and the VR host before starting AC.'
    }
    if(!(Test-Path -LiteralPath $marker)){
        if(@(Get-ChildItem -LiteralPath $root -Filter 'FERRARI16_BACKUP_*' -Force).Count) {
            throw 'A prior backup exists without an isolation marker. Refusing ambiguous state.'
        }
        foreach($name in $pins.Keys) {
            Note "  Checking original and manual copy: $name"
            MatchFile (Join-Path $stock $name) $pins[$name]
            MatchFile (Join-Path $root $name) $pins[$name]
        }
        $iniHash=Checksum (Join-Path $root $ini)
        $srcIniHash=Checksum (Join-Path $stock $ini)
        if($iniHash -cne $knownIni -and $iniHash -cne $srcIniHash) {
            throw 'OutRun2006Tweaks.ini is neither stock nor identical to your original. Settings not touched.'
        }
        if(!(Get-Item -LiteralPath (Join-Path $root $ini)).Length){throw 'Empty OutRun2006Tweaks.ini'}
        $hashes=[ordered]@{}
        foreach($name in $pins.Keys){$hashes[$name]=$pins[$name]}
        $hashes[$ini]=$iniHash
        $prior=@()
        foreach($name in $launchers) {
            $dest=Join-Path $root $name
            if(Test-Path -LiteralPath $dest){
                $allowed=@($qa.ContentSha256.("LAUNCHERS/"+$name))
                if($name -ceq 'MANAGE-ASSETTO-CARS.ps1'){
                    $allowed+='34720fe5f7acc417e0aee0bb912054a6ec32d75ad9714bd9473df3c494d2fdc0'
                    $allowed+='921d806f0f9dc583da64f1bd0e3fa518d6313df867049320a9456e80e219fef9'
                }
                if($allowed -cnotcontains (Checksum $dest)){throw "Unknown existing launcher: $dest"}
                $prior+=$name
            }
        }
        Note '[4/5] Preparing rollback and installing only into OutRun_vr_1...'
        $stash=Join-Path $kit ('prior-'+[guid]::NewGuid().ToString('N'))
        $null=New-Item -Path $stash -ItemType Directory
        $m=[ordered]@{Schema=1;Purpose='FERRARI16_ISOLATED_V003_TEST_COPY';Proof='MANUAL_COPY_VERIFIED_07276ab'
             SourceRoot=$stock;TestRoot=$root;OriginalHashes=$hashes;SourceIniSha256=$srcIniHash
             CreatedUtc=[DateTime]::UtcNow.ToString('o')}
        $tmp=Join-Path $stash 'proof.json'
        $m|ConvertTo-Json -Depth 5|Set-Content -LiteralPath $tmp -Encoding UTF8
        $moved=@()
        try {
            foreach($name in $prior){
                [IO.File]::Move((Join-Path $root $name),(Join-Path $stash $name))
                $moved+=$name
            }
            [IO.File]::Move($tmp,$marker)
            # Its -Install path includes full package/hash/link checks, backup and rollback.
            # No verify-only exit, no nested PowerShell process, no recursive copy.
            & $installer -GameRoot $root -Install
        } catch {
            $why=$_.Exception.Message
            foreach($name in $moved){
                $p=Join-Path $root $name
                if(!(Test-Path -LiteralPath $p)){[IO.File]::Move((Join-Path $stash $name),$p)}
            }
            throw "Installation stopped. Keep the original backup and $stash. $why"
        }
    } else {
        Note '[4/5] Existing installation: checking original backup and installed runtime...'
    }
    Receipt
    Note '[5/5] Opening the manager. Use Open Car Folder, then Refresh. Use this same BAT next time.'
    Note "Cars: $root\ExternalCars\AssettoCorsa\Cars"
    & $manager
    Note '[AC] Manager closed.'
} catch {
    Note ("[AC] STOP: "+$_.Exception.Message)
    Note ("[AC] "+$_.InvocationInfo.PositionMessage)
    exit 1
} finally {
    if($log){$log.Dispose()}
}
