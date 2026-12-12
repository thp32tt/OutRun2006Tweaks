#Requires -Version 5.1
$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
$prepare = Join-Path $root 'PREPARE-FERRARI16-ISOLATED.ps1'
$installScript = Join-Path $root 'INSTALL-FERRARI16-ISOLATED.ps1'
$onceName = 'START-AC-MANAGER-07276ab.bat'
$once = Join-Path $root $onceName
if (!(Test-Path -LiteralPath $once -PathType Leaf)) { throw 'Extract the entire setup ZIP first.' }
$qa = Get-Content -LiteralPath (Join-Path $root 'QA.json') -Raw | ConvertFrom-Json
if ($qa.BuildSourceSha -cne '07276ab33fbf7dd5c3164991bb35152169597259') {
    throw 'Extract the entire 07276ab AC setup ZIP first. Do not mix setup files.'
}
foreach ($file in @($prepare,$installScript)) {
    $leaf = Split-Path -Leaf $file
    $actual = (Get-FileHash -LiteralPath $file -Algorithm SHA256).Hash.ToLowerInvariant()
    if ($actual -cne $qa.ContentSha256.$leaf) { throw "Package hash mismatch: $leaf" }
}
$psExe = Join-Path $PSHOME 'powershell.exe'
Write-Host 'Close OutRun and its VR host first. This creates a NEW test copy and leaves the original untouched.'
$answer = (Read-Host 'Paste the folder containing your untouched v0.03 OR2006C2C.exe').Trim().Trim([char]34)
if ([string]::IsNullOrWhiteSpace($answer)) { throw 'No game folder entered.' }
$source = Get-Item -LiteralPath $answer
if (-not $source.PSIsContainer -or $source.PSProvider.Name -ne 'FileSystem') { throw 'Enter a game folder, not an EXE.' }
if (-not $source.Parent) { throw 'Choose the game subfolder, not a drive root.' }
$tag = [Guid]::NewGuid().ToString('N').Substring(0,8)
$dest = Join-Path $source.Parent.FullName ("OutRun-v003-AC-07276ab-" + $tag)
if (Test-Path -LiteralPath $dest) { throw "Test folder already exists: $dest" }
Write-Host "New test folder: $dest"
& $psExe -NoLogo -NoProfile -ExecutionPolicy Bypass -File $prepare -SourceRoot $source.FullName -TestRoot $dest
if ($LASTEXITCODE -ne 0) { throw 'Original v0.03 verification or copy failed. See the first error above.' }
& $psExe -NoLogo -NoProfile -ExecutionPolicy Bypass -File $installScript -GameRoot $dest
if ($LASTEXITCODE -ne 0) { throw 'AC package or isolated copy verification failed. See the first error above.' }
& $psExe -NoLogo -NoProfile -ExecutionPolicy Bypass -File $installScript -GameRoot $dest -Install
if ($LASTEXITCODE -ne 0) { throw 'AC installation failed. See the first error above.' }
if (-not (Test-Path -LiteralPath (Join-Path $dest 'OPEN-ASSETTO-MANAGER.cmd') -PathType Leaf)) {
    throw 'AC setup returned without installing its manager.'
}
$manager = Join-Path $dest 'MANAGE-ASSETTO-CARS.ps1'
$again = Join-Path $dest $onceName
if (Test-Path -LiteralPath $again) {
    $existingHash = (Get-FileHash -LiteralPath $again -Algorithm SHA256).Hash
    $packageHash = (Get-FileHash -LiteralPath $once -Algorithm SHA256).Hash
    if ($existingHash -cne $packageHash) { throw "Refusing to overwrite a different launcher at $again" }
} else {
    Copy-Item -LiteralPath $once -Destination $again
}
Write-Host "Next time double-click: $again"
Write-Host "Model folder: $dest\ExternalCars\AssettoCorsa\Cars"
Write-Host 'Opening the installed AC manager. Use its Open Car Folder button.'
& $psExe -NoLogo -NoProfile -STA -ExecutionPolicy Bypass -File $manager
if ($LASTEXITCODE -ne 0) { throw 'Manager did not open. See the first error above.' }
