# Removes the BL2 Enhanced effects mod that earlier versions added to the BL2 mod SDK (sdk_mods\unhobblex_effects): only the files its marker
# lists, unmodified, and their compiled copies; the SDK and other mods stay.  Enhanced effects now run in the loader (loader/par_bl2_live.c).
param(
    [Parameter(Mandatory=$true)][string]$GameDirectory,
    [switch]$Remove,
    [switch]$DryRun
)
$ErrorActionPreference='Stop'
$gameDir=[IO.Path]::GetFullPath($GameDirectory).TrimEnd('\')
$gameRoot=[IO.Path]::GetFullPath((Join-Path $gameDir '..\..'))
$modDir=Join-Path $gameRoot 'sdk_mods\unhobblex_effects'
$marker=Join-Path $modDir 'unhobblex.install.json'
if(-not $Remove){throw "BL2's Enhanced effects run in UnhobbleX's loader now and need no SDK mod. This script only removes the old one (-Remove)."}
if(-not (Test-Path -LiteralPath (Join-Path $gameDir 'Borderlands2.exe'))){throw 'Choose the BL2 Binaries\Win32 directory.'}
if(-not (Test-Path -LiteralPath (Join-Path $gameRoot 'WillowGame\CookedPCConsole'))){throw 'The supplied directory is not inside the expected BL2 installation layout.'}
if(Get-Process -Name Borderlands2 -ErrorAction SilentlyContinue){throw 'Close BL2 before changing normal-play SDK support.'}
function Hash([string]$file){
    $sha=[Security.Cryptography.SHA256]::Create();$stream=[IO.File]::OpenRead($file)
    try{return [BitConverter]::ToString($sha.ComputeHash($stream)).Replace('-','')}
    finally{$stream.Dispose();$sha.Dispose()}
}
if(-not (Test-Path -LiteralPath $marker)){throw 'No UnhobbleX normal-play bridge installation found.'}
$state=Get-Content -LiteralPath $marker -Raw | ConvertFrom-Json
foreach($name in @('__init__.py','runtime.py')){
    $target=Join-Path $modDir $name
    if((Hash $target) -ne $state.hashes.$name){throw "Bridge file was modified; preserve it manually before removing: $target"}
}
if(-not $DryRun){
    foreach($name in @('__init__.py','runtime.py','unhobblex.install.json')){Remove-Item -LiteralPath (Join-Path $modDir $name)}
    # Python's compiled copies of the two files, and the folder once nothing else is left in it
    $cache=Join-Path $modDir '__pycache__'
    if(Test-Path -LiteralPath $cache){Get-ChildItem -LiteralPath $cache -File | Where-Object {$_.Name -match '^(__init__|runtime)\.[^.]+\.pyc$'} | Remove-Item}
    foreach($folder in @($cache,$modDir)){if((Test-Path -LiteralPath $folder) -and -not (Get-ChildItem -LiteralPath $folder -Force)){Remove-Item -LiteralPath $folder}}
}
Write-Output ($(if($DryRun){'Would remove the normal-play bridge from '+$modDir+'.'}else{'Normal-play bridge removed.'})+' The shared SDK and other mods are preserved.')
