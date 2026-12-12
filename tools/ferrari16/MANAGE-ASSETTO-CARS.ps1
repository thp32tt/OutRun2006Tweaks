#Requires -Version 5.1
# UI by default. -List: read-only catalog. -Car <leaf> -Slot <id> [-Skin <leaf>] or -Stock:
# check only unless -Launch is explicitly supplied. Never persist a selection.
[CmdletBinding()]
param([switch]$List, [string]$Car, [string]$Slot, [string]$Skin, [switch]$Stock, [switch]$Launch)
$ErrorActionPreference='Stop'
$ManagerRoot=[IO.Path]::GetFullPath($PSScriptRoot).TrimEnd('\','/')
$ManagerSlots=@(
    'Dino 246 GTS','365 GTS/4 Daytona','F50','360 Spider','F355 Spider',
    '575 Superamerica','Testarossa','288 GTO','328 GTS','250 GTO','512 BB',
    'F40','550 Barchetta','F430 Coupe','Enzo / FX','F430 Spider'
)
$ManagerSlots=@(for($i=0; $i -lt $ManagerSlots.Count; ++$i) {
    $id=if($i -eq 15){28}else{$i}
    [pscustomobject]@{Id=$id;Name=$ManagerSlots[$i]}
})

function Get-ManagerEntry([string]$Path,[bool]$Directory) {
    $x=Get-Item -LiteralPath $Path -Force
    if(($x.Attributes -band [IO.FileAttributes]::ReparsePoint) -or
        $x.PSIsContainer -ne $Directory -or $x.FullName.Length -ge 260){
        throw "링크, 너무 긴 경로 또는 잘못된 파일 형식: $Path"
    }
    return $x
}

function Assert-ManagerCopy {
    $p=$ManagerRoot
    while($p){
        $null=Get-ManagerEntry $p $true
        $p=[IO.Path]::GetDirectoryName($p)
    }
    $file=Get-ManagerEntry (Join-Path $ManagerRoot '.ferrari16-isolated.json') $false
    if($file.Length -gt 64KB){throw '격리 사본 정보가 잘못되었습니다.'}
    $m=Get-Content -LiteralPath $file.FullName -Raw -Encoding UTF8 | ConvertFrom-Json
    if($m.Schema -ne 1 -or $m.Purpose -cne 'FERRARI16_ISOLATED_V003_TEST_COPY' -or
        $m.TestRoot -ne $ManagerRoot -or !$m.SourceRoot -or
        [IO.Path]::GetFullPath($m.SourceRoot).TrimEnd('\','/') -eq $ManagerRoot){
        throw '정상적으로 설치한 격리 테스트 폴더에서 실행하세요.'
    }
    foreach($file in 'OR2006C2C.exe','dinput8.dll','outrun-vr-host.exe'){
        $null=Get-ManagerEntry (Join-Path $ManagerRoot $file) $false
    }
}

# Use Framework SHA256 without depending on Get-FileHash module discovery
# in a clean Windows PowerShell process. Keep the manifest's SHA contract.
function Get-ManagerSha256([string]$Path) {
    $stream=$null
    $sha=[Security.Cryptography.SHA256]::Create()
    try {
        $stream=[IO.File]::OpenRead($Path)
        return [BitConverter]::ToString($sha.ComputeHash($stream)).Replace('-','').ToLowerInvariant()
    } finally {
        if($null -ne $stream){$stream.Dispose()}
        $sha.Dispose()
    }
}

# The marker proves the copy was prepared, not that this DLL/host/launcher
# combination is still installed. Use only fixed paths, never paths in a receipt.
function Assert-ManagerInstall([string]$Launcher) {
    $hash=@{}
    $self='MANAGE-ASSETTO-CARS.ps1'
    foreach($name in '.ferrari16-isolated.json','dinput8.dll','outrun-vr-host.exe',$self,$Launcher){
        $item=Get-ManagerEntry (Join-Path $ManagerRoot $name) $false
        $hash[$name]=Get-ManagerSha256 $item.FullName
    }
    foreach($dir in Get-ChildItem -LiteralPath $ManagerRoot -Filter 'FERRARI16_BACKUP_*' -Directory -Force){
        if($dir.Attributes -band [IO.FileAttributes]::ReparsePoint){continue}
        try {
            $item=Get-ManagerEntry (Join-Path $dir.FullName 'manifest.json') $false
            if(!$item.Length -or $item.Length -gt 64KB){continue}
            $b=Get-Content -LiteralPath $item.FullName -Raw -Encoding UTF8 | ConvertFrom-Json
            if($b -is [pscustomobject] -and $b.Schema -eq 1 -and
               'FERRARI16_ISOLATED_ROLLBACK' -ceq $b.Purpose -and $ManagerRoot -eq $b.TestRoot -and
               $b.SourceSha -cmatch '^[a-f0-9]{40}$' -and
               $hash['.ferrari16-isolated.json'] -ceq $b.MarkerSha256 -and
               $hash['dinput8.dll'] -ceq $b.PatchedDll -and $hash['outrun-vr-host.exe'] -ceq $b.PatchedHost -and
               $hash[$self] -ceq $b.Launchers.$self -and $hash[$Launcher] -ceq $b.Launchers.$Launcher){return}
        }catch{continue} # An older, incomplete backup must not hide a current receipt.
    }
    throw '설치 기록과 실행 파일이 일치하지 않습니다. 백업 폴더를 보관하고 새 테스트 사본에 같은 패키지를 설치하세요.'
}

function Get-ManagerCatalog([switch]$Create) {
    Assert-ManagerCopy
    $p=$ManagerRoot
    foreach($part in 'ExternalCars','AssettoCorsa','Cars'){
        $p=Join-Path $p $part
        if(!(Test-Path -LiteralPath $p)){
            if(!$Create){return}
            $null=[IO.Directory]::CreateDirectory($p)
        }
        $null=Get-ManagerEntry $p $true
    }
    return $p
}

function Test-ManagerName([string]$Leaf) {
    return $Leaf -cmatch '\A[A-Za-z0-9_-]{1,96}\z' -and
           $Leaf -notmatch '\A(collider|aux|prn|con|nul|com[0-9]|lpt[0-9])\z'
}

# A skin is one original AC directory name, never a path or a command token.
function Test-ManagerSkinName([string]$Leaf) {
    return $Leaf -cmatch '\A[A-Za-z0-9_-](?:[A-Za-z0-9_. -]{0,94}[A-Za-z0-9_-])?\z' -and
           $Leaf -notmatch '\A(aux|prn|con|nul|com[0-9]|lpt[0-9])(?: *\.|\z)'
}

function Get-ManagerSkins([string]$Leaf) {
    if(!(Test-ManagerName $Leaf)){return}
    $catalog=Get-ManagerCatalog
    if(!$catalog){return}
    $car=Get-ManagerEntry (Join-Path $catalog $Leaf) $true
    $path=Join-Path $car.FullName 'skins'
    if(!(Test-Path -LiteralPath $path)){return}
    $root=Get-Item -LiteralPath $path -Force
    if(!$root.PSIsContainer -or ($root.Attributes -band [IO.FileAttributes]::ReparsePoint) -or
       $root.FullName.Length -ge 260){return}
    # Also account for files and links when detecting ambiguous Windows names.
    $found=@{}
    foreach($entry in Get-ChildItem -LiteralPath $root.FullName -Force){
        if(!(Test-ManagerSkinName $entry.Name)){continue}
        $key=$entry.Name.ToLowerInvariant()
        if($found.ContainsKey($key) -or !$entry.PSIsContainer -or $entry.FullName.Length -ge 260 -or
           ($entry.Attributes -band [IO.FileAttributes]::ReparsePoint)){$found[$key]=$null}
        else{$found[$key]=$entry.Name}
    }
    $found.Values | Where-Object {$_} | Sort-Object
}

function Get-ManagerCars {
    $dir=Get-ManagerCatalog
    if(!$dir){return}
    Get-ChildItem -LiteralPath $dir -Directory -Force | Where-Object {
        (Test-ManagerName $_.Name) -and !($_.Attributes -band [IO.FileAttributes]::ReparsePoint)
    } | Sort-Object Name | ForEach-Object {$_.Name}
}

function Assert-ManagerCar([string]$Leaf,[string]$Id) {
    if(!(Test-ManagerName $Leaf) -or [string[]]$ManagerSlots.Id -cnotcontains $Id){
        throw '원본 차량 폴더와 교체할 차량을 목록에서 선택하세요.'
    }
    if(@(Get-ManagerCars) -cnotcontains $Leaf){throw '선택한 폴더가 없습니다. 목록을 새로 고치세요.'}
    Assert-ManagerInputs (Get-ManagerCatalog) $Leaf
}

function Assert-ManagerInputs([string]$Catalog,[string]$Leaf) {
    $entry=Get-ManagerEntry (Join-Path $Catalog $Leaf) $true
    $folder=$entry.FullName
    # Do not pick a LOD, decode the archive or count this as a runtime pass.
    $kn5=Get-ChildItem -LiteralPath $folder -File -Force | Where-Object {
        $_.Extension -eq '.kn5' -and $_.Name -ne 'collider.kn5' -and $_.Length -gt 0 -and
        !($_.Attributes -band [IO.FileAttributes]::ReparsePoint)
    } | Select-Object -First 1
    if(!$kn5){throw '차량 폴더 바로 아래에 차체 KN5 파일이 없습니다.'}
    $data=Join-Path $folder 'data'
    if(Test-Path -LiteralPath $data){
        $null=Get-ManagerEntry $data $true
        $gauge=Get-ManagerEntry (Join-Path $data 'analog_instruments.ini') $false
        $limit=64KB
    }else{
        $gauge=Get-ManagerEntry (Join-Path $folder 'data.acd') $false
        $limit=16MB
    }
    if(!$gauge.Length -or $gauge.Length -gt $limit){throw '계기판 데이터 파일 크기를 확인하세요.'}
}

function New-ManagerProcess([string]$Leaf,[string]$Id,[string]$Skin,[switch]$Stock) {
    Assert-ManagerCopy
    $p=[Diagnostics.ProcessStartInfo]::new()
    $p.FileName=[IO.Path]::Combine([Environment]::SystemDirectory,'cmd.exe')
    $p.WorkingDirectory=$ManagerRoot
    $p.UseShellExecute=$false
    # Never put model names, slot strings or user paths on the command line.
    $child=$p.EnvironmentVariables
    foreach($key in @($child.Keys)){
        if($key -like 'OUTRUN_VR_ASSETTO_KN5_*' -or $key -like 'OUTRUN_EXT16_SLOT_*' -or
           $key -in 'OUTRUN_EXT16_REQUEST_SLOT','OUTRUN_EXT16_KN5_TEST_ROOT','ERRORLEVEL'){
            $child.Remove($key)
        }
    }
    if($Stock){
        Assert-ManagerInstall 'RUN-FERRARI16-V003-MODEL-OFF.cmd'
        $p.Arguments='/d /v:off /c .\RUN-FERRARI16-V003-MODEL-OFF.cmd vr'
    }else{
        Assert-ManagerCar $Leaf $Id
        Assert-ManagerInstall 'RUN-FERRARI16-V003-PBR-TRACE.cmd'
        if($Skin){
            if(!(Test-ManagerSkinName $Skin) -or @(Get-ManagerSkins $Leaf) -cnotcontains $Skin){
                throw '선택한 차량에 해당 스킨 폴더가 없습니다. 목록을 새로 고치세요.'
            }
            $child['OUTRUN_VR_ASSETTO_KN5_SKIN']=$Skin
        }
        $child['OUTRUN_VR_ASSETTO_KN5_CAR']=$Leaf
        $child['OUTRUN_VR_ASSETTO_KN5_SLOT']=$Id
        $p.Arguments='/d /v:off /c .\RUN-FERRARI16-V003-PBR-TRACE.cmd ac-kn5-manager'
    }
    return $p
}

function Start-ManagerChild($Info) {
    if([Environment]::OSVersion.Platform -ne 'Win32NT'){throw 'Windows에서만 실행할 수 있습니다.'}
    $proc=[Diagnostics.Process]::Start($Info)
    try {
        if(!$proc.WaitForExit(30000)){throw '실행 확인이 지연됩니다. 다시 누르기 전에 게임 상태를 확인하세요.'}
        if($proc.ExitCode -eq 90){throw '게임 실행에 실패했습니다. 게임 실행 파일과 폴더 권한을 확인하세요.'}
        if($proc.ExitCode -ne 0){
            throw "실행 거부 ($($proc.ExitCode)). 기존 게임과 VR 호스트를 닫고 콘솔 메시지를 확인하세요."
        }
    }finally{$proc.Dispose()}
}

function Update-ManagerSkins($Window) {
    $box=$Window.Controls['Skins']
    $box.Items.Clear()
    [void]$box.Items.Add('KN5 기본 외형 (스킨 없음)')
    $box.SelectedIndex=0
    $box.Enabled=$false
    $car=$Window.Controls['Cars'].SelectedItem
    if($car){
        foreach($leaf in Get-ManagerSkins $car){[void]$box.Items.Add($leaf)}
        $box.Enabled=$box.Items.Count -gt 1
    }
}

function Update-ManagerCatalog($Window) {
    $box=$Window.Controls['Cars']
    $previous=$box.SelectedItem
    $box.Items.Clear()
    $Window.Controls['Play'].Enabled=$false
    foreach($leaf in Get-ManagerCars){[void]$box.Items.Add($leaf)}
    $count=$box.Items.Count
    if($count){
        if($previous -and $box.Items.Contains($previous)){$box.SelectedItem=$previous}
        else{
            # Default to the first folder with plausible inputs. Never promise compatibility.
            $catalog=Get-ManagerCatalog
            for($index=0;$index -lt $count;++$index){
                try{Assert-ManagerInputs $catalog ($box.Items[$index])}catch{continue}
                $box.SelectedIndex=$index
                break
            }
            if($box.SelectedIndex -lt 0){$box.SelectedIndex=0}
        }
        $Window.Controls['Play'].Enabled=$true
        $Window.Controls['Status'].Text="차량 폴더 ${count}개 · 실행 후 게임에서 오른쪽에 고른 차량을 선택하세요."
    }else{
        Update-ManagerSkins $Window
        $Window.Controls['Status'].Text='차량 폴더를 연 뒤 원본 AC 차량 폴더를 넣고 새로 고침을 누르세요.'
    }
}

function New-ManagerForm {
    Add-Type -AssemblyName System.Windows.Forms
    Add-Type -AssemblyName System.Drawing
    [Windows.Forms.Application]::EnableVisualStyles()
    $f=[Windows.Forms.Form]::new()
    $f.Text='OutRun 2006 VR  |  AC 차량 관리자'
    $f.StartPosition='CenterScreen'
    $f.FormBorderStyle='FixedDialog'
    $f.MaximizeBox=$false
    $f.Font=[Drawing.Font]::new('Malgun Gothic',10)
    $f.ClientSize=[Drawing.Size]::new(686,415)
    $f.AutoScaleMode='Font'
    function Place($Kind,$Name,$Text,$X,$Y,$W,$H){
        $c=New-Object ('System.Windows.Forms.'+$Kind)
        $c.Name=$Name
        $c.Text=$Text
        $c.SetBounds($X,$Y,$W,$H)
        $f.Controls.Add($c)
        return $c
    }
    $null=Place Label Header '이번 실행에서 차량 한 대만 교체합니다. 주행 물리는 아웃런 그대로입니다.' 22 18 644 26
    $null=Place Label Source '1. 원본 AC 차량 폴더' 22 61 320 25
    $null=Place Label Target '2. 교체할 아웃런 차량' 376 61 285 25
    $cars=Place ComboBox Cars '' 22 90 314 32
    $slots=Place ComboBox Slots '' 376 90 286 32
    $cars.DropDownStyle='DropDownList'
    $cars.DropDownWidth=600
    $slots.DropDownStyle='DropDownList'
    foreach($slot in $ManagerSlots){[void]$slots.Items.Add(('{0:00}   {1}' -f $slot.Id,$slot.Name))}
    $slots.SelectedIndex=2
    $folder=Place Button Open '차량 폴더 열기' 22 131 150 34
    $refresh=Place Button Reload '새로 고침' 182 131 154 34
    $null=Place Label SkinLabel '3. 선택한 AC 차량의 스킨' 376 131 286 25
    $skins=Place ComboBox Skins '' 376 160 286 32
    $skins.DropDownStyle='DropDownList'
    $skins.DropDownWidth=500
    $null=Place Label SkinHelp '원본 차량의 skins 폴더에서 선택합니다. 기본 외형은 KN5 안의 텍스처를 사용합니다.' 22 205 644 28
    $null=Place Label Note '차량 폴더 이름: 영문·숫자·밑줄·하이픈 (최대 96자). 미지원 모델은 순정으로 표시됩니다.' 22 233 644 30
    $status=Place Label Status '' 22 270 644 55
    $status.ForeColor=[Drawing.Color]::MidnightBlue
    $stock=Place Button Stock '순정 외형으로 VR 실행' 22 350 265 43
    $play=Place Button Play '선택한 차량으로 VR 실행' 303 350 359 43
    $play.BackColor=[Drawing.Color]::FromArgb(20,73,141)
    $play.ForeColor=[Drawing.Color]::White
    $play.FlatStyle='Flat'
    $cars.Add_SelectedIndexChanged({
        $win=$this.FindForm()
        try {Update-ManagerSkins $win}
        catch {$win.Controls['Status'].Text=$_.Exception.Message}
    })
    $folder.Add_Click({
        try {
            $info=[Diagnostics.ProcessStartInfo]::new((Get-ManagerCatalog -Create))
            $info.UseShellExecute=$true
            [void][Diagnostics.Process]::Start($info)
        } catch {$this.FindForm().Controls['Status'].Text=$_.Exception.Message}
    })
    $refresh.Add_Click({
        try {Update-ManagerCatalog ($this.FindForm())}
        catch {$this.FindForm().Controls['Status'].Text=$_.Exception.Message}
    })
    $run={
        $win=$this.FindForm()
        $message=$win.Controls['Status']
        try {
            $win.UseWaitCursor=$true
            if($this.Name -eq 'Stock'){
                $plan=New-ManagerProcess -Stock
                $text='순정 외형으로 VR 실행을 요청했습니다.'
            }else{
                $selected=$ManagerSlots[$win.Controls['Slots'].SelectedIndex]
                $skinBox=$win.Controls['Skins']
                $skinLeaf=if($skinBox.SelectedIndex -gt 0){[string]$skinBox.SelectedItem}else{''}
                $plan=New-ManagerProcess ($win.Controls['Cars'].SelectedItem) ([string]$selected.Id) -Skin $skinLeaf
                $text="게임에서 $($selected.Name) 차량을 고르세요. 모델 적용 결과는 게임에서 확인하세요."
            }
            Start-ManagerChild $plan
            $message.Text=$text
        }catch{$message.Text=$_.Exception.Message}
        finally{$win.UseWaitCursor=$false}
    }
    $play.Add_Click($run)
    $stock.Add_Click($run)
    Update-ManagerCatalog $f
    return $f
}

$selection=$PSBoundParameters.ContainsKey('Car') -or $PSBoundParameters.ContainsKey('Slot') -or $PSBoundParameters.ContainsKey('Skin')
if(($List -and ($selection -or $Stock -or $Launch)) -or ($Stock -and $selection)){
    throw 'Use -List, -Stock or -Car <folder> -Slot <id> [-Skin <folder>] separately.'
}
if($List){
    [pscustomobject]@{Cars=@(Get-ManagerCars); Slots=$ManagerSlots} | ConvertTo-Json -Depth 4 -Compress
}elseif($selection -or $Stock -or $Launch){
    $plan=New-ManagerProcess $Car $Slot -Skin $Skin -Stock:$Stock
    if($Launch){Start-ManagerChild $plan}
    else{[pscustomobject]@{Car=$Car;Slot=$Slot;Skin=[string]$Skin;Stock=[bool]$Stock;Checked='FILES_ONLY'} | ConvertTo-Json -Compress}
}else{
    Assert-ManagerCopy
    $window=New-ManagerForm
    try{[void]$window.ShowDialog()}finally{$window.Dispose()}
}
