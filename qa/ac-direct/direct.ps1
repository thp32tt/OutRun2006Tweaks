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
$knownGeneral=@{
 'dinput8.dll'='4eabbf0e20e959e8cf2eeb5c67525afdd734a89241cb7ca837ac508e6d3510eb'
 'outrun-vr-host.exe'='73848000bc537d7a1e4b657022d8353bebfc00c22582bbb2445529e7415ae6a5'
}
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
function KnownRuntimePair([string]$dll,[string]$vrHost) {
    if($dll -ceq $pins['dinput8.dll'] -and $vrHost -ceq $pins['outrun-vr-host.exe']) { return 'STOCK' }
    if($dll -ceq $knownGeneral['dinput8.dll'] -and $vrHost -ceq $knownGeneral['outrun-vr-host.exe']) { return 'GENERAL_9ec10a8' }
    return ''
}
function Receipt {
    MatchFile (Join-Path $root 'OR2006C2C.exe') $pins['OR2006C2C.exe']
    foreach($name in $runtime){ MatchFile (Join-Path $root $name) $qa.ContentSha256.("PAYLOAD/"+$name) }
    foreach($name in $launchers){ MatchFile (Join-Path $root $name) $qa.ContentSha256.("LAUNCHERS/"+$name) }
    $mh=Checksum $marker
    $m=Get-Content -LiteralPath $marker -Raw -Encoding UTF8 | ConvertFrom-Json
    if($m.Schema -ne 1 -or $m.Purpose -cne 'FERRARI16_ISOLATED_V003_TEST_COPY' -or
       $m.TestRoot -ne $root -or $m.SourceRoot -ne $stock -or
       $m.OriginalHashes.'OR2006C2C.exe' -cne $pins['OR2006C2C.exe'] -or
       $m.OriginalHashes.$ini -cnotmatch '^[0-9a-f]{64}$') {
        throw 'Unknown manual copy marker; no changes made.'
    }
    $dllBefore=$m.OriginalHashes.'dinput8.dll'
    $hostBefore=$m.OriginalHashes.'outrun-vr-host.exe'
    if($dllBefore -cnotmatch '^[0-9a-f]{64}$' -or $hostBefore -cnotmatch '^[0-9a-f]{64}$') {
        throw 'Missing original runtime fingerprints.'
    }
    $pair=KnownRuntimePair $dllBefore $hostBefore
    if($m.Proof -ceq 'MANUAL_COPY_VERIFIED_07276ab'){
        if($pair -cne 'STOCK'){throw 'Version 1 requires the original stock runtime pair.'}
    } elseif($m.Proof -ceq 'MANUAL_COPY_PAIR_VERIFIED_07276ab'){
        if(!$pair){
            if($m.ComparedSourceDll -cne $dllBefore -or $m.ComparedSourceHost -cne $hostBefore){
                throw 'Incomplete source-match evidence in the isolation marker.'
            }
            $pair='SOURCE_MATCH'
        }
        if($m.RuntimePair -cne $pair){throw 'Runtime evidence does not match the isolation marker.'}
    } else {throw 'Unknown isolation proof.'}
    $dirs=@(Get-ChildItem -LiteralPath $root -Filter 'FERRARI16_BACKUP_*' -Directory -Force)
    if($dirs.Count -ne 1){ throw 'Expected one verified backup. Keep the original backup folder.' }
    $backupDir=$dirs[0].FullName
    SafePath $backupDir $true
    $fp=Join-Path $backupDir 'manifest.json'
    $null=Checksum $fp
    $b=Get-Content -LiteralPath $fp -Raw -Encoding UTF8 | ConvertFrom-Json
    if($b.SourceSha -cne $sha -or $b.MarkerSha256 -cne $mh -or
       $b.OriginalDll -cne $dllBefore -or $b.OriginalHost -cne $hostBefore) {
        throw 'Wrong backup receipt. Do not reinstall on top of this copy.'
    }
    foreach($name in $runtime){ MatchFile (Join-Path $backupDir $name) $m.OriginalHashes.$name }
    Note "  Verified rollback pair: $pair"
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
        Note '  Checking supported game executable in both distinct folders...'
        MatchFile (Join-Path $stock 'OR2006C2C.exe') $pins['OR2006C2C.exe']
        MatchFile (Join-Path $root 'OR2006C2C.exe') $pins['OR2006C2C.exe']
        $hashes=[ordered]@{'OR2006C2C.exe'=$pins['OR2006C2C.exe']}
        foreach($name in $runtime){
            $p=Join-Path $root $name
            $hashes[$name]=Checksum $p
            Note "  VR1 SHA256 $name = $($hashes[$name])"
            if(!(Get-Item -LiteralPath $p).Length){throw "Empty VR1 runtime file: $name"}
        }
        $pair=KnownRuntimePair $hashes['dinput8.dll'] $hashes['outrun-vr-host.exe']
        $sourceDllHash=$null
        $sourceHostHash=$null
        if($pair){
            Note "  Approved complete VR1 runtime pair: $pair. Original runtime version not required."
        } else {
            # Compare the entire pair, never mix one known file with one new file.
            Note '  Checking whether both VR1 files are identical to the separate original...'
            $sourceDllHash=Checksum (Join-Path $stock 'dinput8.dll')
            $sourceHostHash=Checksum (Join-Path $stock 'outrun-vr-host.exe')
            if($sourceDllHash -cne $hashes['dinput8.dll'] -or $sourceHostHash -cne $hashes['outrun-vr-host.exe']){
                throw 'VR1 pair mismatch. Both hashes are in the AC log. No installation performed.'
            }
            $pair='SOURCE_MATCH'
            Note '  SOURCE_MATCH: both VR1 files verified against the separate original.'
        }
        # Settings are neither installed nor restored. Pin actual VR1 bytes for the installer.
        $hashes[$ini]=Checksum (Join-Path $root $ini)
        if(!(Get-Item -LiteralPath (Join-Path $root $ini)).Length){throw 'Empty OutRun2006Tweaks.ini'}
        $prior=@()
        foreach($name in $launchers) {
            $dest=Join-Path $root $name
            if(Test-Path -LiteralPath $dest){
                $allowed=@($qa.ContentSha256.("LAUNCHERS/"+$name))
                if($name -ceq 'MANAGE-ASSETTO-CARS.ps1'){
                    $allowed+='34720fe5f7acc417e0aee0bb912054a6ec32d75ad9714bd9473df3c494d2fdc0'
                    $allowed+='921d806f0f9dc583da64f1bd0e3fa518d6313df867049320a9456e80e219fef9'
                }
                if($name -ceq 'RUN-FERRARI16-V003-PBR-TRACE.cmd'){
                    $allowed+='c384d5f6554eda2af5a2c3493df0782e24712253714259b613969ddab97e71c2'
                }
                if($allowed -cnotcontains (Checksum $dest)){throw "Unknown existing launcher: $dest"}
                $prior+=$name
            }
        }
        Note '[4/5] Preparing rollback and installing only into OutRun_vr_1...'
        $stash=Join-Path $kit ('prior-'+[guid]::NewGuid().ToString('N'))
        $null=New-Item -Path $stash -ItemType Directory
        $m=[ordered]@{Schema=1;Purpose='FERRARI16_ISOLATED_V003_TEST_COPY';Proof='MANUAL_COPY_PAIR_VERIFIED_07276ab'
             SourceRoot=$stock;TestRoot=$root;OriginalHashes=$hashes;RuntimePair=$pair
             ComparedSourceDll=$sourceDllHash;ComparedSourceHost=$sourceHostHash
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
