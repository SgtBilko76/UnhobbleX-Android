param(
    [string]$GameDirectory,
    [ValidateSet('window1080','window720','fullscreen')][string]$DisplayMode='window1080',
    [ValidateRange(0,3600)][int]$Seconds=180,
    [ValidateSet('enhanced','exact','off')][string]$StartMode='enhanced',
    [switch]$Menu,
    [ValidateRange(1,32)][int]$Threads=8,
    [switch]$Diagnostics,
    [switch]$CallTrace,
    [ValidateRange(16,4096)][int]$CallTraceMaxMB=1024,
    [switch]$NormalDebrisSleep,
    [switch]$ForceDeepSleep2s,
    [switch]$OriginalUpdateRates,
    [switch]$ExperimentalUpdateRates,
    [switch]$CollisionRateExperiment,
    [switch]$QuietClothExperiment,
    [switch]$NoGeometryCache,
    [switch]$VerifyGeometryCache,
    [switch]$OriginalSleepBookkeeping,
    [ValidateScript({$_ -eq 0 -or ($_ -ge 30 -and $_ -le 240)})][int]$FpsLimit=240,
    [switch]$DryRun,
    [string]$RestoreOnly
)
$UxRoot=if((Split-Path $PSScriptRoot -Leaf) -eq 'scripts'){Split-Path $PSScriptRoot}else{$PSScriptRoot}   # repo root in the source tree; the extracted copy keeps everything flat
$ErrorActionPreference='Stop'
. (Join-Path $UxRoot 'tools\SceneDisplay.ps1')
$display=Get-UnhobbleXSceneDisplay -Mode $DisplayMode
. (Join-Path $UxRoot 'tools\GamePaths.ps1')
if(-not $GameDirectory){$GameDirectory=Find-UnhobbleXGameDirectory -Game Mafia2}
if($OriginalUpdateRates -and ($ExperimentalUpdateRates -or $CollisionRateExperiment -or $QuietClothExperiment)){throw 'Choose OriginalUpdateRates or an update-rate experiment; they cannot be combined.'}
if($NoGeometryCache -and $VerifyGeometryCache){throw 'Choose NoGeometryCache or VerifyGeometryCache; they cannot be combined.'}
$geometryCache=$(if($NoGeometryCache){0}elseif($VerifyGeometryCache){2}else{1})
$sleepLookup=(-not $OriginalSleepBookkeeping)
$useCollisionExperiment=[bool]($ExperimentalUpdateRates -or $CollisionRateExperiment)
$useClothExperiment=[bool]($ExperimentalUpdateRates -or $QuietClothExperiment)
if($CallTrace){$Diagnostics=$true}
$game=[IO.Path]::GetFullPath($GameDirectory).TrimEnd('\')
$personal=Join-Path ([Environment]::GetFolderPath('LocalApplicationData')) '2K Games\Mafia II'
$exe=Join-Path $game 'mafia2.exe'
$source=Join-Path $UxRoot 'loader\PhysXLoader.dll'
$introFiles=@('sds\video\Logos.bik','sds\video\Logos.wmv','sds\video\NVidia_logo.bik')
$managed=@('PhysXLoader.dll','physx_loader.log','par_prof.txt','par_window.txt','par_bgactive.txt')+$introFiles
function Hash([string]$p) { (Get-FileHash -LiteralPath $p -Algorithm SHA256).Hash }
function Is-Running { return Test-UnhobbleXSceneGameRunning mafia2 }
function Restore([string]$run) {
    if(Is-Running){throw 'Close Mafia II before restoration; the saved backup is retained.'}
    $manifest=Get-Content -LiteralPath (Join-Path $run 'manifest.json') -Raw | ConvertFrom-Json
    if($manifest.game -ne $game -or $manifest.personal -ne $personal){throw 'Manifest does not match this game/personal directory.'}
    $allowed=@();foreach($name in $managed){$allowed+=Join-Path $game $name}
    foreach($entry in $manifest.files){
        $path=[IO.Path]::GetFullPath($entry.path)
        if($path -notin $allowed -and -not $path.StartsWith($personal.TrimEnd('\')+'\',[StringComparison]::OrdinalIgnoreCase)) {throw 'Restoration target outside the protected directories.'}
        $backup=[IO.Path]::GetFullPath((Join-Path $run $entry.backup))
        if(-not $backup.StartsWith([IO.Path]::GetFullPath($run).TrimEnd('\')+'\',[StringComparison]::OrdinalIgnoreCase)){throw 'Backup path outside the report directory.'}
        if($entry.existed){
            if((Hash $backup) -ne $entry.hash){throw "Backup hash mismatch: $path"}
            for($attempt=0;;++$attempt){
                try {Copy-Item -LiteralPath $backup -Destination $path -Force;break}
                catch {if($attempt -ge 9){throw};Start-Sleep -Milliseconds 300}
            }
            if((Hash $path) -ne $entry.hash){throw "Restoration mismatch: $path"}
        } elseif(Test-Path -LiteralPath $path){Remove-Item -LiteralPath $path -Force}
    }
    @{verified=$true;original_files=@($manifest.files).Count;new_personal_files='preserved';at=(Get-Date).ToString('o')} | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $run 'restoration.json')
    Write-Output "Original loader, saves and settings verified restored. Results: $run"
}
if(Is-Running){throw 'Close Mafia II before starting this protected preview.'}
if($RestoreOnly){Restore ([IO.Path]::GetFullPath($RestoreOnly));return}
if(-not (Test-Path -LiteralPath $source)){throw 'Build loader\build.bat first.'}
if(-not (Test-Path -LiteralPath $exe)){throw "Mafia II Classic not found: $exe"}
if((Hash $exe) -ne '44BEFAD4C249CE9F22EC5DFF3DF9860B82C4A62B850352D3383743D86BE7C0A9'){throw 'Only the inspected Mafia II Classic executable is supported.'}
# Check the runtime the loader will actually choose. Never substitute a core.
$localCore=Join-Path $game 'PhysXCore.dll'
$core=$localCore
# Same order as loader\physx_loader.c: beside the loader, then the core the panel pinned from the game's own PhysX installer, then the installed runtime.
if(-not (Test-Path -LiteralPath $core)){$core=Join-Path $game 'UnhobbleX_PhysX\v2.8.3\PhysXCore.dll'}
if(-not (Test-Path -LiteralPath $core)){
    $registry=[Microsoft.Win32.RegistryKey]::OpenBaseKey([Microsoft.Win32.RegistryHive]::LocalMachine,[Microsoft.Win32.RegistryView]::Registry32)
    try {
        foreach($key in @('SOFTWARE\NVIDIA Corporation\PhysX\Runtimes','SOFTWARE\Ageia Technologies')){
            $runtime=$registry.OpenSubKey($key)
            if($runtime){try {$base=$runtime.GetValue('PhysXCore Path');if($base){$candidate=Join-Path $base 'v2.8.3\PhysXCore.dll';if(Test-Path -LiteralPath $candidate){$core=$candidate;break}}}finally{$runtime.Dispose()}}
        }
    }finally{$registry.Dispose()}
}
if(-not (Test-Path -LiteralPath $core) -or (Hash $core) -ne '8768AADE3D87FA1E782F445554582D88B62F2A2FB6070ED616FA8BB64B6F9E85') {throw "This cloth preview requires the verified 2010 PhysX 2.8.3 core (found: $core). Install or Update Mafia II in Games / install to pin the game's own core. No runtime files were changed."}
if($CallTrace -and !$DryRun){
    $captureSource=Join-Path $UxRoot 'tools\PhysXCallCapture.cs'
    if(!(Test-Path -LiteralPath $captureSource)){$captureSource=Join-Path $PSScriptRoot 'PhysXCallCapture.cs'}
    Add-Type -Path $captureSource -ReferencedAssemblies System.dll,System.Core.dll,System.Web.Extensions.dll
}
if($DryRun){Write-Output "Geometry-query cache: $geometryCache (1 = normal, 2 = native verification); faster sleep bookkeeping: $sleepLookup.";Write-Output "Update-rate experiments: collision=$useCollisionExperiment, quiet cloth=$useClothExperiment (both off by default).";Write-Output "Validated Mafia II Classic and 2010 core. $Seconds-second protected Mode 3 preview; $StartMode start; rendering cap $FpsLimit FPS (0 = uncapped), adaptive cloth target 60 FPS; original saves/settings restored after exit; direct benchmark by default (-Menu for manual launch). $(if($display.Windowed){'Uses current APEX PhysX settings; Medium/High exercises cloth and debris.'}else{'Fullscreen: highest graphics settings, APEX PhysX High included (written to the profile, restored afterwards).'}) F5/F6 change modes. Settling-based deep sleep by default; -ForceDeepSleep2s enables the old debug cutoff; emission and lifetimes remain native.";return}
$run=Join-Path $(if(Test-Path -LiteralPath (Join-Path $UxRoot 'minisim')){Join-Path $UxRoot 'minisim\results'}else{Join-Path $UxRoot 'results'}) ((Get-Date -Format 'yyyyMMdd-HHmmss')+'-mafia2-mode3')
New-Item -ItemType Directory -Path (Join-Path $run 'backups') -Force | Out-Null
$paths=@();foreach($name in $managed){$paths+=Join-Path $game $name}
$videoConfig=Join-Path $personal 'Saves\videoconfig.cfg'
if(-not (Test-Path -LiteralPath $videoConfig)){$paths+=$videoConfig}
if(Test-Path -LiteralPath $personal){$paths+=Get-ChildItem -LiteralPath $personal -File -Recurse | ForEach-Object FullName}
$entries=@();$index=0
foreach($path in $paths){
    $exists=Test-Path -LiteralPath $path;$backup="backups\$index.bin";++$index
    $entry=@{path=$path;existed=$exists;backup=$backup;hash=$null}
    if($exists){$entry.hash=Hash $path;Copy-Item -LiteralPath $path -Destination (Join-Path $run $backup)}
    $entries+=$entry
}
@{game=$game;personal=$personal;files=$entries;seconds=$Seconds;mode=$StartMode;benchmark=(-not $Menu);diagnostics=[bool]$Diagnostics;fps_limit=$FpsLimit;call_trace=[bool]$CallTrace;call_trace_max_mb=$CallTraceMaxMB;debug_deep_sleep_2s=[bool]$ForceDeepSleep2s;settled_deep_sleep=(-not $NormalDebrisSleep);motion_update_budgets=($useCollisionExperiment -or $useClothExperiment);collision_rate_experiment=$useCollisionExperiment;quiet_cloth_experiment=$useClothExperiment;geometry_query_cache=$geometryCache;cheap_sleep_bookkeeping=$sleepLookup} | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath (Join-Path $run 'manifest.json')
$environment=@{};$process=$null;$callCapture=$null
try {
    $video=if(Test-Path -LiteralPath $videoConfig){([IO.File]::ReadAllText($videoConfig).Trim() -split '\s+')}else{@('0','0','1920','1080','0','0','0','0')}
    if($video.Count -ne 8 -or @($video|Where-Object {$_ -notmatch '^\d+$'}).Count){throw 'Unrecognised Mafia II video settings; the protected files will be restored.'}
    $video[0]='20';$video[1]='20';$video[2]=[string]$display.Width;$video[3]=[string]$display.Height;$video[4]=[string][int](!$display.Windowed)
    [void][IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($videoConfig))
    [IO.File]::WriteAllText($videoConfig,($video -join ' '))
    if(-not $display.Windowed){$gameParams=@((Join-Path $game 'edit\tables\gameparams.bin'),(Join-Path (Split-Path $game -Parent) 'edit\tables\gameparams.bin')) | Where-Object {Test-Path -LiteralPath $_} | Select-Object -First 1
        if(-not $gameParams){throw 'Mafia II edit\tables\gameparams.bin was not found; the protected files will be restored.'}
        foreach($line in Set-UnhobbleXMafia2MaxGraphics (Join-Path $personal 'Saves') $gameParams){Write-Output "Highest graphics settings (profile $line); yours are restored afterwards."}}
    foreach($name in @('PXPAR','PXPAR_MAFIA_START_MODE','PXPAR_MAFIA_BENCHMARK','PXPAR_PROF','PXPAR_CALL_TRACE','PXPAR_MAFIA_FPS_LIMIT','PXPAR_MAFIA_DEEP_SLEEP_2S','PXPAR_MAFIA_SETTLED_DEEP_SLEEP','PXPAR_MAFIA_UPDATE_RATES','PXPAR_MAFIA_COLLISION_RATE','PXPAR_MAFIA_CLOTH_MOTION','PXPAR_MAFIA_GEOMETRY_CACHE','PXPAR_MAFIA_SLEEP_LOOKUP','SteamAppId','SteamGameId')){$environment[$name]=[Environment]::GetEnvironmentVariable($name,'Process')}
    $env:PXPAR=[string]$Threads;$env:PXPAR_MAFIA_START_MODE=$StartMode;$env:PXPAR_PROF=$(if($Diagnostics){'1'}else{'0'});$env:SteamAppId='50130';$env:SteamGameId='50130'
    $env:PXPAR_MAFIA_BENCHMARK=$(if($Menu){'0'}else{'1'})
    $env:PXPAR_CALL_TRACE=$(if($CallTrace){'1'}else{'0'})
    $env:PXPAR_MAFIA_FPS_LIMIT=[string]$FpsLimit
    $env:PXPAR_MAFIA_DEEP_SLEEP_2S=$(if($ForceDeepSleep2s){'1'}else{'0'})
    $env:PXPAR_MAFIA_SETTLED_DEEP_SLEEP=$(if($NormalDebrisSleep){'0'}else{'1'})
    $env:PXPAR_MAFIA_GEOMETRY_CACHE=[string]$geometryCache
    $env:PXPAR_MAFIA_SLEEP_LOOKUP=$(if($sleepLookup){'1'}else{'0'})
    $env:PXPAR_MAFIA_UPDATE_RATES='0'
    $env:PXPAR_MAFIA_COLLISION_RATE=$(if($useCollisionExperiment){'1'}else{'0'})
    $env:PXPAR_MAFIA_CLOTH_MOTION=$(if($useClothExperiment){'1'}else{'0'})
    Copy-Item -LiteralPath $source -Destination (Join-Path $game 'PhysXLoader.dll') -Force
    if($Diagnostics){[IO.File]::WriteAllText((Join-Path $game 'par_prof.txt'),'')}
    elseif(Test-Path -LiteralPath (Join-Path $game 'par_prof.txt')){Remove-Item -LiteralPath (Join-Path $game 'par_prof.txt')}
    if(-not $Menu){foreach($name in $introFiles){$path=Join-Path $game $name;if(Test-Path -LiteralPath $path){Remove-Item -LiteralPath $path}}}
    if(-not $Menu -and $display.Windowed){[IO.File]::WriteAllText((Join-Path $game 'par_bgactive.txt'),'')}
    Write-Output 'Mafia II Classic Mode 3: adaptive cloth iterations, 60 FPS target. Native emission, IDs and lifetimes retained.'
    Write-Output "Update-rate experiments: collision=$useCollisionExperiment, quiet cloth=$useClothExperiment. Movement stays at native cadence."
    if($ForceDeepSleep2s){Write-Output 'DEBUG: forced freeze after 2 seconds, including airborne debris; no support or force wake.'}
    elseif(!$NormalDebrisSleep){Write-Output 'Settled debris enters deep sleep after 0.25 seconds of stable contact, or after 1.5 seconds if supported and slow. Airborne debris stays active. Support checks are grouped by spatial cell about once per two seconds, budgeted to 64 rows per packet visit with up to 0.5 seconds deferral; meaningful velocity/displacement changes wake debris immediately. Complex shape lists use private clones up to 4096 nodes.'}
    Write-Output "Frame cap: $FpsLimit FPS (0 = uncapped). Detailed PhysX profiler: $([bool]$Diagnostics). Per-second performance samples are saved with the results."
    Write-Output $(if($Menu){'Manual menu launch selected.'}else{'Starting the built-in benchmark automatically; startup videos skipped.'})
    Write-Output $(if($display.Windowed){'Uses current APEX PhysX settings (Medium/High exercises cloth and debris).'}else{'Fullscreen uses the highest graphics settings, APEX PhysX High included.'})
    Write-Output 'F5/F6 change Off/Exact/Enhanced. The time limit closes the preview. Original saves/settings are restored, so progress is not retained.'
    Write-Output "Recovery after interruption: .\Mafia2_TestMode3.ps1 -GameDirectory '$game' -RestoreOnly '$run'"
    if($CallTrace){Write-Output "Per-call trace enabled ($CallTraceMaxMB MB limit): inclusive wall timings at intercepted boundaries, not every internal function. Profiling can change FPS."}
    $process=Start-Process -FilePath $exe -WorkingDirectory $game -PassThru
    if($CallTrace){$callCapture=New-Object FixPhysx.PhysXCallCapture -ArgumentList $process.Id,$run,$CallTraceMaxMB;$callCapture.Start()}
    $process.Id | Set-Content -LiteralPath (Join-Path $run 'pid.txt')
    $watch=[Diagnostics.Stopwatch]::StartNew();$shown=@{};$samples=@();$mapping=$null;$view=$null;$lastCpu=0.0;$lastTime=0.0;$lastFrames=0
    while(-not $process.HasExited -and ($Seconds -eq 0 -or $watch.Elapsed.TotalSeconds -lt $Seconds)){
        [void]$process.WaitForExit(1000)
        if(-not $process.HasExited){
            $process.Refresh();$elapsed=$watch.Elapsed.TotalSeconds;$cpu=$process.TotalProcessorTime.TotalSeconds
            if(-not $mapping){try {$mapping=[IO.MemoryMappedFiles.MemoryMappedFile]::OpenExisting("PhysXParCtl_$($process.Id)");$view=$mapping.CreateViewAccessor(0,32768,[IO.MemoryMappedFiles.MemoryMappedFileAccess]::Read)}catch {}}
            $frames=0;if($view){$frames=$view.ReadUInt32(0x1404)}
            $samples+=[pscustomobject]@{seconds=$elapsed;cpu_cores=($cpu-$lastCpu)/($elapsed-$lastTime);working_set_mb=$process.WorkingSet64/1MB;threads=$process.Threads.Count;frames=$frames;fps=($frames-$lastFrames)/($elapsed-$lastTime)}
            $lastCpu=$cpu;$lastTime=$elapsed;$lastFrames=$frames
        }
        $log=Join-Path $game 'physx_loader.log'
        if(Test-Path -LiteralPath $log){foreach($line in (Get-Content -LiteralPath $log -ErrorAction SilentlyContinue | Where-Object {$_ -match 'par/mafia:'})){if(-not $shown.ContainsKey($line)){$shown[$line]=$true;Write-Output $line}}}
    }
    if(-not $process.HasExited){[void]$process.CloseMainWindow();if(-not $process.WaitForExit(10000)){Stop-Process -Id $process.Id;$process.WaitForExit()}}
} finally {
    if($callCapture){try {
        $callCapture.Stop();if($callCapture.Error){Write-Warning $callCapture.Error}
        $captureReportPath=Join-Path $run 'physx-calls-summary.json'
        if(Test-Path -LiteralPath $captureReportPath){
            $captureReport=Get-Content -LiteralPath $captureReportPath -Raw | ConvertFrom-Json
            Write-Output "Call trace: $($captureReport.recorded_calls) records; dropped $($captureReport.dropped_records); file-limit omissions $($captureReport.not_saved_by_file_limit); pending $($captureReport.pending_records_at_end). Results: $run"
            if(!$captureReport.recorded_calls -or $captureReport.dropped_records -or $captureReport.not_saved_by_file_limit -or $captureReport.pending_records_at_end -or !$captureReport.process_exited){Write-Warning 'Call trace is empty or incomplete; inspect physx-calls-summary.json before interpreting totals.'}
        } else {Write-Warning 'Call trace summary missing; capture did not complete.'}
    }catch {Write-Warning $_}}
    try {
        if($view){$view.Dispose()};if($mapping){$mapping.Dispose()}
        if($samples){$samples | Export-Csv -LiteralPath (Join-Path $run 'performance.csv') -NoTypeInformation}
    } catch {Write-Warning "Performance recording failed; continuing restoration: $_"}
    foreach($name in $environment.Keys){[Environment]::SetEnvironmentVariable($name,$environment[$name],'Process')}
    if($process -and -not $process.HasExited){Stop-Process -Id $process.Id;$process.WaitForExit()}
    try {
        $log=Join-Path $game 'physx_loader.log'
        if(Test-Path -LiteralPath $log){
            Copy-Item -LiteralPath $log -Destination (Join-Path $run 'physx_loader.log')
            $text=Get-Content -LiteralPath $log -Raw
            $clothLogs=[regex]::Matches($text,'par/mafia: cloth step').Count
            @{call_trace_requested=[bool]$CallTrace;call_trace_summary_present=(Test-Path -LiteralPath (Join-Path $run 'physx-calls-summary.json'));settled_deep_sleep_installed=($text -match 'par/mafia/deep: settling sleep installed');debug_deep_sleep_installed=($text -match 'par/mafia/deep: DEBUG');deep_sleep_work_logged=($text -match 'par/mafia/deep: particle visits checked [0-9]+, frozen [1-9]');debris_sleep_installed=($text -match 'par/mafia/sleep: resting contact reuse installed');debris_sleep_work_logged=($text -match 'particle visits checked [0-9]+, slept [1-9]');ready=($text -match 'par/mafia: Mode 3 cloth preview ready');benchmark_requested=($text -match 'requesting native benchmark');benchmark_profile_ready=($text -match 'requesting native benchmark: profile/main menu ready');benchmark_action_queued=($text -match 'native benchmark menu action queued');benchmark_scene_opened=($text -match 'native benchmark scene-open request submitted');cloth_steps_logged=$clothLogs;exception_logged=($text -match 'EXCEPTION code=');note=$(if($clothLogs){'Cloth simulation recorded. See performance.csv for one-second frame/CPU samples and the log for optional profiling.'}else{'No cloth steps recorded; this run does not validate gameplay performance.'})} | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $run 'report.json')
        }
    } finally {Restore $run; if($env:UNHOBBLEX_SCENE_CLEANUP_RECEIPT){[IO.File]::WriteAllText($env:UNHOBBLEX_SCENE_CLEANUP_RECEIPT,'complete')}}
}
