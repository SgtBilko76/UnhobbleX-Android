param(
    [Parameter(Mandatory = $true)][string]$GameDirectory,
    [ValidateSet('window1080','window720','fullscreen')][string]$DisplayMode='window1080',
    [switch]$BackgroundLaunch,
    [Parameter(Mandatory = $true)][string]$LaunchUrl,
    [string]$SceneLabel = 'Arkham PhysX test',
    [ValidateRange(0, 3600)][int]$CloseAfterSeconds = 70,
    [int]$ControlPanelPid = 0
)
$UxRoot=if((Split-Path $PSScriptRoot -Leaf) -eq 'scripts'){Split-Path $PSScriptRoot}else{$PSScriptRoot}   # repo root in the source tree; the extracted copy keeps everything flat

$ErrorActionPreference = 'Stop'
. (Join-Path $UxRoot 'tools\SceneDisplay.ps1')
$display=Get-UnhobbleXSceneDisplay -Mode $DisplayMode -BackgroundLaunch:$BackgroundLaunch

$gameExe = Join-Path $GameDirectory 'ShippingPC-BmGame.exe'
$panelExe = Join-Path $UxRoot 'tools\UnhobbleX\UnhobbleX.exe'
$panelBat = Join-Path $UxRoot 'StartControlPanel.bat'
$documents = [Environment]::GetFolderPath('MyDocuments')
$engineIni = Join-Path $documents 'Square Enix\Batman Arkham Asylum GOTY\BmGame\Config\BmEngine.ini'
$backupIni = "$engineIni.arkham-benchmark-backup"
$inputIni = Join-Path $documents 'Square Enix\Batman Arkham Asylum GOTY\BmGame\Config\BmInput.ini'
$inputBackupIni = "$inputIni.arkham-benchmark-backup"
$userIni = Join-Path $documents 'Square Enix\Batman Arkham Asylum GOTY\BmGame\Config\UserEngine.ini'       # the launcher's choices, which the game also reads
$userBackupIni = "$userIni.arkham-benchmark-backup"
$temporaryMarker = '; UNHOBBLEX TEMPORARY: Arkham benchmark startup movie override'
$temporaryInputMarker = '; UNHOBBLEX TEMPORARY: Arkham benchmark normal mouse-look override'

if (-not (Test-Path -LiteralPath $gameExe -PathType Leaf)) { throw "Game executable not found: $gameExe" }
if ($ControlPanelPid -eq 0 -and -not (Test-Path -LiteralPath $panelBat -PathType Leaf)) { throw "Control panel launcher not found: $panelBat" }
if (-not (Test-Path -LiteralPath $engineIni -PathType Leaf)) { throw "Arkham config not found: $engineIni" }
if (-not (Test-Path -LiteralPath $inputIni -PathType Leaf)) { throw "Arkham input config not found: $inputIni" }
$arkhamRunning=$false
foreach($process in @(Get-Process -Name 'ShippingPC-BmGame' -ErrorAction SilentlyContinue)) {
    try {if(Test-UnhobbleXSceneProcessActive $process){$arkhamRunning=$true}} finally {$process.Dispose()}
}
if ($arkhamRunning) {
    throw 'Arkham is already running. Close it before starting this benchmark.'
}

function Read-ConfigText([string]$Path) {
    $bytes = [IO.File]::ReadAllBytes($Path)
    $encoding = [Text.Encoding]::Default
    $preamble = [byte[]]@()
    $offset = 0
    if ($bytes.Length -ge 3 -and $bytes[0] -eq 0xEF -and $bytes[1] -eq 0xBB -and $bytes[2] -eq 0xBF) {
        $encoding = [Text.UTF8Encoding]::new($false)
        $preamble = [byte[]](0xEF, 0xBB, 0xBF)
        $offset = 3
    } elseif ($bytes.Length -ge 2 -and $bytes[0] -eq 0xFF -and $bytes[1] -eq 0xFE) {
        $encoding = [Text.UnicodeEncoding]::new($false, $false)
        $preamble = [byte[]](0xFF, 0xFE)
        $offset = 2
    } elseif ($bytes.Length -ge 2 -and $bytes[0] -eq 0xFE -and $bytes[1] -eq 0xFF) {
        $encoding = [Text.UnicodeEncoding]::new($true, $false)
        $preamble = [byte[]](0xFE, 0xFF)
        $offset = 2
    }
    [pscustomobject]@{
        Text = $encoding.GetString($bytes, $offset, $bytes.Length - $offset)
        Encoding = $encoding
        Preamble = $preamble
    }
}

function Write-ConfigText([string]$Path, [string]$Text, [Text.Encoding]$Encoding, [byte[]]$Preamble) {
    $payload = $Encoding.GetBytes($Text)
    $bytes = New-Object byte[] ($Preamble.Length + $payload.Length)
    if ($Preamble.Length -gt 0) { [Array]::Copy($Preamble, 0, $bytes, 0, $Preamble.Length) }
    [Array]::Copy($payload, 0, $bytes, $Preamble.Length, $payload.Length)
    [IO.File]::WriteAllBytes($Path, $bytes)
}

function Get-ConfigWithStartupMoviesDisabled([string]$Text) {
    $sectionPattern = '(?ms)^(?<header>\[FullScreenMovie\][^\r\n]*\r?\n)(?<body>.*?)(?=^\[|\z)'
    $section = [regex]::Match($Text, $sectionPattern)
    if (-not $section.Success) { return $null }

    $body = $section.Groups['body'].Value
    $disabledBody = [regex]::Replace($body, '(?im)^([ \t]*)(\+?StartupMovies[ \t]*=)', '$1;$2')
    if ($disabledBody -eq $body) { return $null }

    $replacement = $section.Groups['header'].Value + $disabledBody
    return $Text.Substring(0, $section.Index) + $replacement + $Text.Substring($section.Index + $section.Length)
}

function Get-ConfigWithMouseInversionDisabled([string]$Text) {
    $sectionPattern = '(?ms)^(?<header>\[Engine\.PlayerInput\][^\r\n]*\r?\n)(?<body>.*?)(?=^\[|\z)'
    $section = [regex]::Match($Text, $sectionPattern)
    if (-not $section.Success) { return $null }

    $body = $section.Groups['body'].Value
    if ($body -notmatch '(?im)^[ \t]*bInvertMouse[ \t]*=[ \t]*true[ \t\r]*$') { return $Text }

    $disabledBody = [regex]::Replace($body, '(?im)^([ \t]*bInvertMouse[ \t]*=[ \t]*)true([ \t\r]*)$', '$1false$2')
    $newLine = if ($Text.Contains("`r`n")) { "`r`n" } else { "`n" }
    $replacement = $section.Groups['header'].Value + $temporaryInputMarker + $newLine + $disabledBody
    return $Text.Substring(0, $section.Index) + $replacement + $Text.Substring($section.Index + $section.Length)
}

function Set-WindowPosition([IntPtr]$Handle, [int]$X, [int]$Y) {
    if ($Handle -eq [IntPtr]::Zero) { return $false }
    # Only position the game. Preserve stacking and never wait on its startup UI thread.
    $flags = 0x0001 -bor 0x0004 -bor 0x0010 -bor 0x0040 -bor 0x4000 # NOSIZE, NOZORDER, NOACTIVATE, SHOWWINDOW, ASYNCWINDOWPOS
    return [ArkhamWindowPlacement]::SetWindowPos($Handle, [IntPtr]::Zero, $X, $Y, 0, 0, $flags)
}

function Get-WindowBounds([IntPtr]$Handle) {
    $rect = [ArkhamWindowPlacement+RECT]::new()
    if (-not [ArkhamWindowPlacement]::GetWindowRect($Handle, [ref]$rect)) { return $null }
    [pscustomobject]@{ Left = $rect.Left; Top = $rect.Top; Right = $rect.Right; Bottom = $rect.Bottom; Width = $rect.Right - $rect.Left; Height = $rect.Bottom - $rect.Top }
}

function Get-ControlPanelProcesses {
    if ($ControlPanelPid -gt 0) { Get-Process -Id $ControlPanelPid -ErrorAction SilentlyContinue }
    else { Get-Process -Name 'ParControl', 'ParControl.next', 'UnhobbleX', 'UnhobbleX.next', 'UnhobbleX.updated' -ErrorAction SilentlyContinue }
}

if (Test-Path -LiteralPath $backupIni -PathType Leaf) {
    $currentConfig = Read-ConfigText $engineIni
    if ($currentConfig.Text.Contains($temporaryMarker)) {
        Write-Warning 'Found an interrupted prior run; restoring its saved BmEngine.ini first.'
        [IO.File]::Copy($backupIni, $engineIni, $true)
        Remove-Item -LiteralPath $backupIni -Force
    } elseif ((Get-FileHash -LiteralPath $backupIni -Algorithm SHA256).Hash -eq (Get-FileHash -LiteralPath $engineIni -Algorithm SHA256).Hash) {
        Remove-Item -LiteralPath $backupIni -Force
    } elseif ((Get-ConfigWithStartupMoviesDisabled (Read-ConfigText $backupIni).Text) -ceq $currentConfig.Text) {
        $staleBackupPath = "$backupIni.stale-$(Get-Date -Format 'yyyyMMdd-HHmmss')"
        $suffix = 1
        while (Test-Path -LiteralPath $staleBackupPath) {
            $staleBackupPath = "$backupIni.stale-$(Get-Date -Format 'yyyyMMdd-HHmmss')-$suffix"
            $suffix++
        }
        Move-Item -LiteralPath $backupIni -Destination $staleBackupPath
        Write-Warning "Archived the stale recovery copy and kept the current logo-skipping config: $staleBackupPath"
    } else {
        throw "A recovery backup already exists and the config has changed independently: $backupIni"
    }
}

if (Test-Path -LiteralPath $inputBackupIni -PathType Leaf) {
    $currentInputConfig = Read-ConfigText $inputIni
    if ($currentInputConfig.Text.Contains($temporaryInputMarker)) {
        Write-Warning 'Found an interrupted prior run; restoring its saved BmInput.ini first.'
        [IO.File]::Copy($inputBackupIni, $inputIni, $true)
        Remove-Item -LiteralPath $inputBackupIni -Force
    } elseif ((Get-FileHash -LiteralPath $inputBackupIni -Algorithm SHA256).Hash -eq (Get-FileHash -LiteralPath $inputIni -Algorithm SHA256).Hash) {
        Remove-Item -LiteralPath $inputBackupIni -Force
    } elseif ((Get-ConfigWithMouseInversionDisabled (Read-ConfigText $inputBackupIni).Text) -ceq $currentInputConfig.Text) {
        $staleInputBackupPath = "$inputBackupIni.stale-$(Get-Date -Format 'yyyyMMdd-HHmmss')"
        $suffix = 1
        while (Test-Path -LiteralPath $staleInputBackupPath) {
            $staleInputBackupPath = "$inputBackupIni.stale-$(Get-Date -Format 'yyyyMMdd-HHmmss')-$suffix"
            $suffix++
        }
        Move-Item -LiteralPath $inputBackupIni -Destination $staleInputBackupPath
        Write-Warning "Archived the stale recovery copy and kept the current BmInput.ini: $staleInputBackupPath"
    } else {
        throw "A recovery backup already exists and the input config has changed independently: $inputBackupIni"
    }
}

if (Test-Path -LiteralPath $userBackupIni -PathType Leaf) {       # only a fullscreen run makes this copy, and removes it when it ends
    Write-Warning 'Found an interrupted prior run; restoring its saved UserEngine.ini first.'
    [IO.File]::Copy($userBackupIni, $userIni, $true)
    Remove-Item -LiteralPath $userBackupIni -Force
}

[IO.File]::Copy($engineIni, $backupIni, $false)
$gameProcess = $null
$userBackupCreated = $false
$configBackupCreated = $true
$inputBackupCreated = $false
try {
    $config = Read-ConfigText $engineIni
    $sectionPattern = '(?ms)^(?<header>\[FullScreenMovie\][^\r\n]*\r?\n)(?<body>.*?)(?=^\[|\z)'
    $section = [regex]::Match($config.Text, $sectionPattern)
    if (-not $section.Success) { throw 'Could not find the [FullScreenMovie] section in BmEngine.ini.' }
    $body = $section.Groups['body'].Value
    $newLine = if ($config.Text.Contains("`r`n")) { "`r`n" } else { "`n" }
    $disabledBody = [regex]::Replace($body, '(?im)^([ \t]*)(\+?StartupMovies[ \t]*=)', '$1;$2')
    if ($disabledBody -eq $body -and $body -notmatch '(?im)^[ \t]*;[ \t]*\+?StartupMovies[ \t]*=') {
        throw 'No StartupMovies entries were found in BmEngine.ini.'
    }
    if ($disabledBody -eq $body) { Write-Host 'Startup logo movies are already disabled; preserving that setting.' }
    $replacement = $section.Groups['header'].Value + $temporaryMarker + $newLine + $disabledBody
    $modifiedConfig = $config.Text.Substring(0, $section.Index) + $replacement + $config.Text.Substring($section.Index + $section.Length)
    if (-not $display.Windowed) {                                     # fullscreen: the launcher's highest settings (SceneDisplay.ps1), PhysX High, 16xQ anti-aliasing
        $maxGraphics = Get-UnhobbleXMaxGraphics 'Arkham'
        $modifiedConfig = Set-UnhobbleXIniText $modifiedConfig $maxGraphics
        if (Test-Path -LiteralPath $userIni -PathType Leaf) {
            [IO.File]::Copy($userIni, $userBackupIni, $false)
            $userBackupCreated = $true
            Set-UnhobbleXIniFile $userIni $maxGraphics
        }
        Write-Host 'Fullscreen: highest graphics settings for this run (Very High detail, 16xQ anti-aliasing, 16x anisotropic filtering, PhysX High); yours are restored afterward.'
    }
    Write-ConfigText $engineIni $modifiedConfig $config.Encoding $config.Preamble

    $inputConfig = Read-ConfigText $inputIni
    $modifiedInputConfig = Get-ConfigWithMouseInversionDisabled $inputConfig.Text
    if ($null -eq $modifiedInputConfig) { throw 'Could not find the [Engine.PlayerInput] section in BmInput.ini.' }
    if ($modifiedInputConfig -cne $inputConfig.Text) {
        [IO.File]::Copy($inputIni, $inputBackupIni, $false)
        $inputBackupCreated = $true
        Write-ConfigText $inputIni $modifiedInputConfig $inputConfig.Encoding $inputConfig.Preamble
        Write-Host 'Temporarily disabled inverted mouse look for this run; your saved input setting will be restored afterward.'
    } else {
        Write-Host 'Mouse look is already non-inverted; preserving the saved input setting.'
    }

    Add-Type -AssemblyName System.Windows.Forms
    Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
public static class ArkhamWindowPlacement {
    [StructLayout(LayoutKind.Sequential)] public struct RECT { public int Left; public int Top; public int Right; public int Bottom; }
    [DllImport("user32.dll", SetLastError=true)] public static extern bool SetWindowPos(IntPtr hWnd, IntPtr hWndInsertAfter, int X, int Y, int cx, int cy, uint uFlags);
    [DllImport("user32.dll", SetLastError=true)] public static extern bool GetWindowRect(IntPtr hWnd, out RECT lpRect);
    [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
    [DllImport("user32.dll")] public static extern bool IsIconic(IntPtr hWnd);
    [DllImport("user32.dll", SetLastError=true)] public static extern bool ShowWindowAsync(IntPtr hWnd, int nCmdShow);
}
'@

    $panelProcesses = @(Get-ControlPanelProcesses)
    if ($panelProcesses.Count -eq 0) {
        Write-Host 'Starting StartControlPanel.bat...'
        & $panelBat
        $panelDeadline = [DateTime]::UtcNow.AddSeconds(20)
        do {
            $panelProcesses = @(Get-ControlPanelProcesses)
            if ($panelProcesses.Count -gt 0) { break }
            Start-Sleep -Milliseconds 250
        } while ([DateTime]::UtcNow -lt $panelDeadline)
        if ($panelProcesses.Count -eq 0) { throw 'StartControlPanel.bat did not start UnhobbleX.exe.' }
    } else {
        Write-Host 'The PhysX control panel is already running; using its existing window.'
    }

    Write-Host "Starting $SceneLabel ($($display.Label), $(if($CloseAfterSeconds){"maximum $CloseAfterSeconds seconds"}else{'auto-close off; close the game when finished'}))."
    $start=@{FilePath=$gameExe;WorkingDirectory=$GameDirectory;ArgumentList=@($LaunchUrl,$(if($display.Windowed){'-windowed'}else{'-fullscreen'}),("-ResX="+$display.Width),("-ResY="+$display.Height));PassThru=$true;WindowStyle='Minimized'}
    if(!$display.BackgroundLaunch){$start.WindowStyle='Normal'}
    $gameProcess = Start-Process @start
    $timer = [Diagnostics.Stopwatch]::StartNew()
    $gamePlaced = $false
    $focusStateReported = $false
    $focusCheckDeadline = [DateTime]::UtcNow.AddSeconds(10)
    $placementDeadline = [DateTime]::UtcNow.AddSeconds(30)

    while ($CloseAfterSeconds -eq 0 -or $timer.Elapsed.TotalSeconds -lt $CloseAfterSeconds) {
        $gameProcess.Refresh()
        if ($gameProcess.HasExited) { break }

        # The control panel belongs to the user: do not move, show, raise or activate it.
        # Restrict placement to the game and bound retries if its window never becomes ready.
        if ($display.Windowed -and -not $gamePlaced -and [DateTime]::UtcNow -lt $placementDeadline -and $gameProcess.MainWindowHandle -ne [IntPtr]::Zero) {
            $gameHandle = $gameProcess.MainWindowHandle
            [void]([ArkhamWindowPlacement]::ShowWindowAsync($gameHandle, $(if($display.BackgroundLaunch){4}else{1})))
            $area = [System.Windows.Forms.Screen]::PrimaryScreen.WorkingArea
            # ShowWindowAsync may still be queued. Do not calculate placement from
            # the minimized icon rectangle; retry after the game processes restore.
            $gameBounds = if (-not [ArkhamWindowPlacement]::IsIconic($gameHandle)) { Get-WindowBounds $gameHandle } else { $null }
            if ($gameBounds) {
                $gameY = $area.Top + [Math]::Max(0, [int][Math]::Floor(($area.Height - $gameBounds.Height) / 2))
                $gamePlaced = Set-WindowPosition $gameHandle $area.Left $gameY
                if ($gamePlaced) { Write-Host 'Requested game placement on the left side of the primary display; the control panel stays in place.' }
            }
        }

        if ($display.BackgroundLaunch -and -not $focusStateReported -and [DateTime]::UtcNow -ge $focusCheckDeadline) {
            $gameHandle = $gameProcess.MainWindowHandle
            if ($gameHandle -ne [IntPtr]::Zero -and [ArkhamWindowPlacement]::GetForegroundWindow() -eq $gameHandle) {
                Write-Warning 'Arkham has foreground focus. Switch to the panel when ready; the launcher will not force focus.'
            } else {
                Write-Host 'The launcher leaves keyboard and mouse focus with your chosen app.'
            }
            $focusStateReported = $true
        }

        Start-Sleep -Milliseconds 250
    }

    $gameProcess.Refresh()
    if (-not $gameProcess.HasExited) {
        Write-Host "The $CloseAfterSeconds-second limit was reached; force-closing Arkham."
        Stop-Process -Id $gameProcess.Id -Force
        $gameProcess.WaitForExit()
    } else {
        if ($gameProcess.ExitCode -ne 0) { throw "Arkham exited with error code $($gameProcess.ExitCode). Check the game's crash dialog and physx_loader.log before retrying." }
        Write-Host 'Arkham exited before the time limit.'
    }
} finally {
    if ($gameProcess) {
        try {
            $gameProcess.Refresh()
            if (-not $gameProcess.HasExited) {
                Stop-Process -Id $gameProcess.Id -Force -ErrorAction SilentlyContinue
                $gameProcess.WaitForExit()
            }
        } finally { $gameProcess.Dispose() }
    }
    if ($inputBackupCreated -and (Test-Path -LiteralPath $inputBackupIni -PathType Leaf)) {
        [IO.File]::Copy($inputBackupIni, $inputIni, $true)
        Remove-Item -LiteralPath $inputBackupIni -Force
        Write-Host 'Restored the original BmInput.ini.'
    }
    if ($userBackupCreated -and (Test-Path -LiteralPath $userBackupIni -PathType Leaf)) {
        [IO.File]::Copy($userBackupIni, $userIni, $true)
        Remove-Item -LiteralPath $userBackupIni -Force
        Write-Host 'Restored the original UserEngine.ini.'
    }
    if ($configBackupCreated -and (Test-Path -LiteralPath $backupIni -PathType Leaf)) {
        [IO.File]::Copy($backupIni, $engineIni, $true)
        Remove-Item -LiteralPath $backupIni -Force
        Write-Host 'Restored the original BmEngine.ini.'
    }
    if($env:UNHOBBLEX_SCENE_CLEANUP_RECEIPT){[IO.File]::WriteAllText($env:UNHOBBLEX_SCENE_CLEANUP_RECEIPT,'complete')}
}
