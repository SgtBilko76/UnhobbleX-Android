param([Parameter(Mandatory=$true)][string]$GameDirectory,[switch]$Remove,[switch]$DryRun)
$UxRoot=if((Split-Path $PSScriptRoot -Leaf) -eq 'scripts'){Split-Path $PSScriptRoot}else{$PSScriptRoot}   # repo root in the source tree; the extracted copy keeps everything flat
$ErrorActionPreference='Stop'
$gameDir=[IO.Path]::GetFullPath($GameDirectory)
$exe=Join-Path $gameDir 'MirrorsEdge.exe'
$package= [IO.Path]::GetFullPath((Join-Path $gameDir '..\TdGame\CookedPC\Effects\PXPar_ImpactEffects.upk'))
$original=Join-Path (Split-Path $package) 'PX_ImpactEffects.upk'
$manifestPath=Join-Path $gameDir 'par_me_install.json'
$backupRoot=Join-Path $gameDir 'unhobblex_me_backup'
$targets=@((Join-Path $gameDir 'par_allow280.txt'),(Join-Path $gameDir 'par_me_effects.txt'),(Join-Path $gameDir 'par_me_private_glass.txt'),$package)
function Hash($path){(Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash}
if(Get-Process MirrorsEdge -ErrorAction SilentlyContinue){throw 'Close Mirror''s Edge before changing the Mode 3 installation.'}
# Only setting up needs the verified executable; removal restores files this script owns (each checked against its recorded hash), so it still works after a game update.
if(-not $Remove -and (-not (Test-Path -LiteralPath $exe) -or (Hash $exe) -ne 'A0F653B63B299D5D3899B8B4FA6E4D47EEB390BF26B1F020710482EABFE297F0')){throw 'Unsupported Mirror''s Edge executable.'}
$manifest=$null
$oldManifestText=if(Test-Path -LiteralPath $manifestPath){[IO.File]::ReadAllText($manifestPath)}else{$null}
if(Test-Path -LiteralPath $manifestPath){
    $manifest=Get-Content -LiteralPath $manifestPath -Raw | ConvertFrom-Json
    if($manifest.files.Count -ne $targets.Count){throw 'Invalid Mirror''s Edge installation manifest.'}
    for($i=0;$i -lt $targets.Count;++$i){
        if($manifest.files[$i].path -ne $targets[$i] -or $manifest.files[$i].backup -ne "$i.bin"){throw 'Unexpected installation restoration target.'}
        if($manifest.files[$i].existed -and -not (Test-Path -LiteralPath (Join-Path $backupRoot "$i.bin"))){throw 'Original Mode 3 installation backup is missing.'}
    }
}
if($Remove){
    if(-not $manifest){Write-Output 'Mirror''s Edge Mode 3 has no owned installation; existing files preserved.';return}
    if($DryRun){Write-Output 'Restore the four owned Mode 3 files from the installation manifest.';return}
    # Validate all ownership before any restoration; preserve third-party edits.
    foreach($entry in $manifest.files){
        if((Test-Path -LiteralPath $entry.path) -and (Hash $entry.path) -ne $entry.installedHash){throw "Mode 3 file changed after installation; preserved: $($entry.path)"}
        if($entry.existed -and (Hash (Join-Path $backupRoot $entry.backup)) -ne $entry.hash){throw 'Original Mode 3 backup hash mismatch.'}
    }
    foreach($entry in $manifest.files){
        if($entry.existed){Copy-Item -LiteralPath (Join-Path $backupRoot $entry.backup) -Destination $entry.path -Force; if((Hash $entry.path) -ne $entry.hash){throw 'Mode 3 restoration verification failed.'}}
        elseif(Test-Path -LiteralPath $entry.path){Remove-Item -LiteralPath $entry.path -Force}
    }
    Remove-Item -LiteralPath $manifestPath
    Write-Output 'Mirror''s Edge Mode 3 removed; original opt-ins/package restored. Backup files retained for recovery.'
    return
}
if(-not (Test-Path -LiteralPath $original -PathType Leaf)){throw 'Mirror''s Edge is missing PX_ImpactEffects.upk. Restore the game asset and retry setup.'}
if($DryRun){
    if($manifest){
        foreach($entry in $manifest.files){if((Test-Path -LiteralPath $entry.path) -and (Hash $entry.path) -ne $entry.installedHash){throw "Mode 3 file changed after installation; preserved: $($entry.path)"}}
    }
    Write-Output 'Install Mirror''s Edge action-bridge opt-ins and the private 3500/450 glass package for Pro Max. Normal play starts Exact.'
    return
}
# Generate and verify the private asset before changing any installed file.
$generatedRoot=Join-Path ([IO.Path]::GetTempPath()) ('UnhobbleX-ME-'+[Guid]::NewGuid().ToString('N'))
[void][IO.Directory]::CreateDirectory($generatedRoot)
$generated=Join-Path $generatedRoot 'PXPar_ImpactEffects.upk'
$writing=$false; $rollback=@()
try {
    try{& (Join-Path $UxRoot 'tools\me_glass_asset.ps1') -Source $original -Output $generated | Out-Null}
    catch{throw "Could not generate the Mirror's Edge glass package. $($_.Exception.Message)"}
    if(-not $manifest){
        [void][IO.Directory]::CreateDirectory($backupRoot)
        $files=@()
        for($i=0;$i -lt $targets.Count;++$i){
            $exists=Test-Path -LiteralPath $targets[$i]
            $files+=@{path=$targets[$i];existed=$exists;backup="$i.bin";hash=$(if($exists){Hash $targets[$i]}else{$null});installedHash=$null}
            if($exists){Copy-Item -LiteralPath $targets[$i] -Destination (Join-Path $backupRoot "$i.bin") -Force}
        }
        $manifest=@{files=$files}
    } else {
        foreach($entry in $manifest.files){if((Test-Path -LiteralPath $entry.path) -and (Hash $entry.path) -ne $entry.installedHash){throw "Mode 3 file changed after installation; preserved: $($entry.path)"}}
    }
    for($i=0;$i -lt $targets.Count;++$i){
        $exists=Test-Path -LiteralPath $targets[$i]
        $rollback+=@{path=$targets[$i];existed=$exists;backup=(Join-Path $generatedRoot "rollback-$i.bin")}
        if($exists){Copy-Item -LiteralPath $targets[$i] -Destination $rollback[$i].backup}
    }
    $privateHash=Hash $generated
    for($i=0;$i -lt 3;++$i){$manifest.files[$i].installedHash='E3B0C44298FC1C149AFBF4C8996FB92427AE41E4649B934CA495991B7852B855'}
    $manifest.files[3].installedHash=$privateHash
    $writing=$true
    $manifest | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath $manifestPath
    Copy-Item -LiteralPath $generated -Destination $package -Force
    for($i=0;$i -lt 3;++$i){[IO.File]::WriteAllBytes($targets[$i],[byte[]]@())}
    foreach($entry in $manifest.files){if((Hash $entry.path) -ne $entry.installedHash){throw 'Mode 3 installation verification failed.'}}
    Write-Output 'Mirror''s Edge action bridge installed. Enhanced threads stock effects, and Pro Max adds extra action effects and flight. F6/F5 step through modes.'
} catch {
    if($writing){
        foreach($entry in $rollback){
            if($entry.existed){Copy-Item -LiteralPath $entry.backup -Destination $entry.path -Force}
            elseif(Test-Path -LiteralPath $entry.path){Remove-Item -LiteralPath $entry.path}
        }
        if($null -ne $oldManifestText){[IO.File]::WriteAllText($manifestPath,$oldManifestText)}elseif(Test-Path -LiteralPath $manifestPath){Remove-Item -LiteralPath $manifestPath}
    }
    throw
} finally {
    foreach($name in @('PXPar_ImpactEffects.upk','PXPar_ImpactEffects.json')){$file=Join-Path $generatedRoot $name;if(Test-Path -LiteralPath $file){Remove-Item -LiteralPath $file}}
    foreach($entry in $rollback){if(Test-Path -LiteralPath $entry.backup){Remove-Item -LiteralPath $entry.backup}}
    [IO.Directory]::Delete($generatedRoot)
}
