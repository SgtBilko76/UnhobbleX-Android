# Cryo_TestScene.ps1 - the Cryostasis Tech Demo as a test scene: 1920 x 1080 titled window, software PhysX, UnhobbleX loader in place for the run.
# Everything this script changes in the demo folder is backed up first and restored (and verified by hash) after the demo closes:
#   config.cfg       resolution 1920 x 1080, @r.windowed = 1, @p.hardware = 0 (CPU PhysX, the path UnhobbleX speeds up; 1 while the NVIDIA setting is GPU PhysX), @r.shadermodel = 4 (Direct3D 10;
#                    the Direct3D 9 path crashes on the test machine). The demo rewrites config.cfg on exit, so it is restored afterwards.
#   PhysXLoader.dll  the demo has none of its own (it uses the system loader); ours is added for the run unless UnhobbleX is already installed.
#   physx_par.txt    threads for the hook ('0' = start in Off; switch modes from the panel or with F5 / F6).
#   par_window.txt   turns the demo's borderless window into a titled window at 0,0 (client area = the 1920 x 1080 back buffer).
#   par_bgactive.txt keeps the demo running at full size when another window (the control panel) has the focus.
#   -Marker <names>  empty marker files beside the loader for this run only (for example par_stillstat.txt); -Loader <dll> uses that loader for this run
#                    even where UnhobbleX is installed. Both are backed up and restored like the rest.
# The demo refuses to start without -exec "@g.benchmark 1" (what its own launcher passes).
param(
    [Parameter(Mandatory = $true)][string]$GameDirectory,
    [ValidateSet('window1080','window720','fullscreen')][string]$DisplayMode='window1080',
    [ValidateRange(0, 3600)][int]$Seconds = 300,
    [ValidateSet('off', 'exact')][string]$StartMode = 'exact',
    [ValidateRange(1, 32)][int]$Threads = 12,                            # 12 measured about 6% faster than 8; capped at the CPU's threads below
    [ValidateRange(640, 3840)][int]$Width = 1920,
    [ValidateRange(480, 2160)][int]$Height = 1080,
    [string[]]$Marker = @(),
    [string]$Loader,
    [switch]$DryRun,
    [string]$RestoreOnly
)
$ErrorActionPreference = 'Stop'
$UxRoot=if((Split-Path $PSScriptRoot -Leaf) -eq 'scripts'){Split-Path $PSScriptRoot}else{$PSScriptRoot}   # repo root in the source tree; the extracted copy keeps everything flat
. (Join-Path $UxRoot 'tools\SceneDisplay.ps1')
$display=Get-UnhobbleXSceneDisplay -Mode $DisplayMode -Width $(if($PSBoundParameters.ContainsKey('Width')){$Width}else{0}) -Height $(if($PSBoundParameters.ContainsKey('Height')){$Height}else{0})
$Width=$display.Width;$Height=$display.Height
if (-not $PSBoundParameters.ContainsKey('Threads')) { $Threads = [Math]::Max(2, [Math]::Min(12, [Environment]::ProcessorCount)) }
trap {                                                                     # the panel shows only the last lines; keep the full error
    try { $f = Join-Path $(if($env:UNHOBBLEX_DATA){$env:UNHOBBLEX_DATA}else{Join-Path ([Environment]::GetFolderPath('LocalApplicationData')) 'UnhobbleX'}) 'cryo-scenes'; New-Item -ItemType Directory -Force -Path $f | Out-Null
          ("$(Get-Date -Format s) $($_.Exception.Message)`r`n$($_.InvocationInfo.PositionMessage)`r`n$($_.ScriptStackTrace)") | Set-Content -LiteralPath (Join-Path $f 'last-error.txt') } catch { }
    break
}
$dir = [IO.Path]::GetFullPath($GameDirectory)
$exe = Join-Path $dir 'cryostasis.exe'
$cfg = Join-Path $dir 'config.cfg'
$ourLoader = Join-Path $UxRoot 'loader\PhysXLoader.dll'
function Hash($path) {                                                     # .NET directly: Get-FileHash is missing when PSModulePath comes from PowerShell 7
    $sha = [Security.Cryptography.SHA256]::Create(); $fs = [IO.File]::OpenRead($path)
    try { [BitConverter]::ToString($sha.ComputeHash($fs)).Replace('-', '') } finally { $fs.Dispose(); $sha.Dispose() }
}
function Demo-Running { return Test-UnhobbleXSceneGameRunning cryostasis }
# GPU PhysX is the NVIDIA Control Panel's PhysX processor setting (physxGpuId not all zero, or Auto-select).  The demo has its own "hardware PhysX" switch (@p.hardware) and
# creates software scenes when it is 0 whatever the NVIDIA setting says, so on GPU the scene leaves it on 1; for the CPU runs UnhobbleX speeds up it is 0.
function Test-GpuPhysX {
    try {
        $hive = [Microsoft.Win32.RegistryKey]::OpenBaseKey('LocalMachine', 'Registry64')
        $nv = $hive.OpenSubKey('SYSTEM\CurrentControlSet\Services\nvlddmkm\Parameters\NVAPI')
        if ($nv) { try { $id = $nv.GetValue('physxGpuId'); if ($id -is [byte[]]) { foreach ($b in $id) { if ($b) { return $true } } } } finally { $nv.Dispose() } }
        $nv = $hive.OpenSubKey('SYSTEM\CurrentControlSet\Services\nvlddmkm\Parameters\Global\NVTweak')
        if ($nv) { try { if ($nv.GetValue('NvCplPhysxAuto') -eq 1) { return $true } } finally { $nv.Dispose() } }
    } catch { }
    return $false
}
$gpuPhysX = Test-GpuPhysX
function Is-Ours($path) { (Test-Path -LiteralPath $path) -and ([IO.File]::ReadAllText($path, [Text.Encoding]::GetEncoding(28591)).Contains('physx_loader attach')) }

function Restore-Run($run) {
    $manifest = Get-Content -Raw -LiteralPath (Join-Path $run 'manifest.json') | ConvertFrom-Json
    if (Demo-Running) { throw 'Close the Cryostasis demo before restoring.' }
    $verified = 0
    foreach ($entry in $manifest.files) {
        for ($attempt = 0; ; ++$attempt) {                                  # handles can outlive the process briefly
            try {
                if ($entry.existed) { Copy-Item -LiteralPath (Join-Path $run $entry.backup) -Destination $entry.path -Force }
                elseif (Test-Path -LiteralPath $entry.path) { Remove-Item -LiteralPath $entry.path -Force }
                break
            } catch { if ($attempt -ge 9) { throw }; Start-Sleep -Milliseconds 300 }
        }
        if ($entry.existed) {
            if ((Hash $entry.path) -ne $entry.sha256) { throw "Restored file does not match its backup: $($entry.path)" }
        } elseif (Test-Path -LiteralPath $entry.path) { throw "Could not remove the added file: $($entry.path)" }
        ++$verified
    }
    Write-Output "Restored and verified $verified files in $dir."
}

if ($RestoreOnly) { Restore-Run ([IO.Path]::GetFullPath($RestoreOnly)); exit 0 }
if (-not (Test-Path -LiteralPath $exe -PathType Leaf)) { throw "cryostasis.exe not found in $dir" }
if (-not (Test-Path -LiteralPath $cfg -PathType Leaf)) { throw "config.cfg not found in $dir (run the demo's TechDemoLauncher.exe once)." }
if (Demo-Running) { throw 'Close the Cryostasis demo before starting the test scene.' }

$loaderPath = Join-Path $dir 'PhysXLoader.dll'
$installed = Is-Ours $loaderPath
if (-not $installed -and (Test-Path -LiteralPath $loaderPath)) { throw 'The demo folder has a PhysXLoader.dll that is not UnhobbleX''s. Remove it (or install UnhobbleX from Games / install) first.' }
if ($Loader) { $ourLoader = [IO.Path]::GetFullPath($Loader) }
if ((-not $installed -or $Loader) -and -not (Test-Path -LiteralPath $ourLoader)) { throw "UnhobbleX loader not found: $ourLoader" }
$Marker = @($Marker | ForEach-Object { $_ -split ',' } | Where-Object { $_ })     # -File passes a comma list as one string
foreach ($m in $Marker) { if ($m -notmatch '^par_[A-Za-z0-9_]+\.txt$') { throw "Not a loader marker file name: $m" } }
$changes = @('config.cfg', 'physx_par.txt', 'par_window.txt', 'par_bgactive.txt', 'physx_loader.log') + $(if ($installed -and -not $Loader) { @() } else { @('PhysXLoader.dll') }) + $Marker
if ($DryRun) {
    [pscustomobject]@{ Game = 'Cryostasis Tech Demo'; Directory = $dir; Window = $display.Label; Physics = $(if ($gpuPhysX) { 'GPU (@p.hardware = 1, NVIDIA Control Panel)' } else { 'CPU (@p.hardware = 0)' })
        StartMode = $StartMode; Threads = $Threads; Seconds = $Seconds; LoaderAlreadyInstalled = $installed; FilesChangedAndRestored = ($changes -join ', ') }
    exit 0
}

$run = Join-Path $(if($env:UNHOBBLEX_DATA){$env:UNHOBBLEX_DATA}else{Join-Path ([Environment]::GetFolderPath('LocalApplicationData')) 'UnhobbleX'}) ('cryo-scenes\' + (Get-Date -Format 'yyyyMMdd-HHmmss'))
New-Item -ItemType Directory -Force -Path $run | Out-Null
$files = foreach ($name in $changes) {
    $path = Join-Path $dir $name; $existed = Test-Path -LiteralPath $path
    if ($existed) { Copy-Item -LiteralPath $path -Destination (Join-Path $run $name) }
    [pscustomobject]@{ path = $path; existed = $existed; backup = $name; sha256 = $(if ($existed) { Hash $path } else { $null }) }
}
@{ game = 'Cryostasis Tech Demo'; directory = $dir; files = @($files) } | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath (Join-Path $run 'manifest.json')
Write-Output "Backup: $run (restore by hand with: Cryo_TestScene.ps1 -GameDirectory `"$dir`" -RestoreOnly `"$run`")"

$demo = $null
try {
    $maxGraphics = if ($display.Windowed) { [ordered]@{} } else { Get-UnhobbleXMaxGraphics 'Cryo' }   # fullscreen: the demo launcher's highest settings (SceneDisplay.ps1)
    $keep = Get-Content -LiteralPath $cfg | Where-Object { $_ -notmatch '^@(r\.windowed|v\.sx|v\.sy|p\.hardware|r\.shadermodel)\s' -and ($maxGraphics.Count -eq 0 -or $_ -notmatch ('^(' + (($maxGraphics.Keys | ForEach-Object { [regex]::Escape($_) }) -join '|') + ')\s')) }
    $keep += @("@v.sx = $Width", "@v.sy = $Height", ("@r.windowed = "+[int]$display.Windowed), "@p.hardware = $([int]$gpuPhysX)", '@r.shadermodel = 4')
    foreach ($key in $maxGraphics.Keys) { $keep += "$key = $($maxGraphics[$key])" }
    if ($maxGraphics.Count) { Write-Output 'Fullscreen: highest graphics settings for this run (best textures, real shadows, motion blur, caustics, 16x anisotropic filtering); config.cfg is restored afterwards.' }
    Set-Content -LiteralPath $cfg -Value $keep -Encoding ascii
    if (-not $installed -or $Loader) { Copy-Item -LiteralPath $ourLoader -Destination $loaderPath -Force }
    foreach ($m in $Marker) { Set-Content -LiteralPath (Join-Path $dir $m) -Value '' -Encoding ascii }
    Set-Content -LiteralPath (Join-Path $dir 'physx_par.txt') -Value $(if ($StartMode -eq 'off') { '0' } else { "$Threads" }) -Encoding ascii
    if($display.Windowed) {
        Set-Content -LiteralPath (Join-Path $dir 'par_window.txt') -Value '0 0' -Encoding ascii
        Set-Content -LiteralPath (Join-Path $dir 'par_bgactive.txt') -Value '' -Encoding ascii
    } else { foreach($name in @('par_window.txt','par_bgactive.txt')){[IO.File]::Delete((Join-Path $dir $name))} }
    $demo = Start-Process -FilePath $exe -ArgumentList '-exec', '"@g.benchmark 1"' -WorkingDirectory $dir -PassThru
    $physxText = if ($gpuPhysX) { 'GPU PhysX (NVIDIA Control Panel)' } else { "CPU PhysX, mode $StartMode ($Threads threads)" }
    Write-Output "Cryostasis Tech Demo started: $($display.Label), $physxText. $(if($Seconds){"Closes after $Seconds s or when the demo ends."}else{'Auto-close off; close the demo when finished.'})"
    if($Seconds -eq 0){$demo.WaitForExit()}
    if ($Seconds -gt 0 -and -not $demo.WaitForExit($Seconds * 1000)) {
        Write-Output 'Time limit reached; closing the demo.'
        [void]$demo.CloseMainWindow()
        if (-not $demo.WaitForExit(10000)) { Stop-Process -Id $demo.Id -Force; [void]$demo.WaitForExit(10000) }
    } else { Write-Output "The demo exited (code $($demo.ExitCode))." }
} finally {
    if ($demo -and -not $demo.HasExited) { Stop-Process -Id $demo.Id -Force -ErrorAction SilentlyContinue; [void]$demo.WaitForExit(10000) }
    $log = Join-Path $dir 'physx_loader.log'
    if (Test-Path -LiteralPath $log) { Copy-Item -LiteralPath $log -Destination (Join-Path $run 'physx_loader.run.log') -ErrorAction SilentlyContinue }
    Restore-Run $run
    if ($env:UNHOBBLEX_SCENE_CLEANUP_RECEIPT) { [IO.File]::WriteAllText($env:UNHOBBLEX_SCENE_CLEANUP_RECEIPT, 'complete') }
}
