@echo off
setlocal
rem builds UnhobbleX.exe (WinForms, .NET Framework 4.x) - no installer, no dependencies
cd /d "%~dp0"
rem Optional output filename lets a preview build coexist with a running panel.
set "OUT=UnhobbleX.exe"
if not "%~1"=="" set "OUT=%~1"
set "CSC="
call "%~dp0..\vsenv.bat" >nul 2>&1
if defined VSROOT if exist "%VSROOT%\MSBuild\Current\Bin\Roslyn\csc.exe" set "CSC=%VSROOT%\MSBuild\Current\Bin\Roslyn\csc.exe"
if not defined CSC set "CSC=%windir%\Microsoft.NET\Framework\v4.0.30319\csc.exe"
rem A complete panel must contain the loader. Never silently build an incomplete release.
if not exist "..\..\loader\PhysXLoader.dll" (
    echo Missing loader\PhysXLoader.dll. Build the loader first.
    exit /b 1
)
set RES=/resource:"..\..\loader\PhysXLoader.dll",PhysXLoader.dll
set RES=%RES% /resource:"..\SceneDisplay.ps1",SceneDisplay.ps1
set RES=%RES% /resource:"..\..\scripts\takes\bl2_fridge.json",Take.bl2_fridge.json
set RES=%RES% /resource:"..\..\scripts\takes\mafia2_distillery.json",Take.mafia2_distillery.json
set RES=%RES% /resource:"..\..\scripts\takes\mafia2_distillery_targets.json",Take.mafia2_distillery_targets.json
set RES=%RES% /resource:"..\..\scripts\takes\metroll_revolution_wall.json",Take.metroll_revolution_wall.json
rem Mini-game content (MiniGame.cs stages it on first play). The prebuilt game exe is a separate binary input: release.py --standalone-exe
rem supplies it, or a local playground\independent\build.bat build; a panel built without it reports that the tab is not included.
set RES=%RES% /resource:"..\..\assets\minigame\arena\arena.uxb",MiniGame.arena.uxb
set RES=%RES% /resource:"..\..\assets\minigame\arena\texture1.png",MiniGame.texture1.png
set RES=%RES% /resource:"..\..\assets\minigame\arena\texture3.jpg",MiniGame.texture3.jpg
set RES=%RES% /resource:"..\..\assets\3d\watergun_rig.uxw",MiniGame.watergun_rig.uxw
set RES=%RES% /resource:"..\..\assets\3d\rabbit.ply",MiniGame.rabbit.ply
if exist "..\..\playground\build\StandalonePlayground.exe" set RES=%RES% /resource:"..\..\playground\build\StandalonePlayground.exe",MiniGame.StandalonePlayground.exe
if exist "..\..\playground\build\StandalonePlayground.exe" set RES=%RES% /resource:"..\..\assets\licenses\Jolt.LICENSE.txt",MiniGame.Jolt.LICENSE.txt
rem The release packager supplies version attributes inside its isolated build tree.
set "RELEASEINFO="
if defined UNHOBBLEX_RELEASE_INFO set RELEASEINFO="%UNHOBBLEX_RELEASE_INFO%"
"%CSC%" /nologo /target:winexe /optimize+ /platform:anycpu /win32icon:"..\..\assets\branding\unhobblex.ico" /resource:"..\..\assets\branding\unhobblex.ico",UnhobbleX.Icon /out:"%OUT%" %RES% /resource:"..\..\assets\audio\deep-glide-off.wav",UnhobbleX.Sound.off /resource:"..\..\assets\audio\deep-glide-exact.wav",UnhobbleX.Sound.exact /resource:"..\..\assets\audio\deep-glide-enhanced.wav",UnhobbleX.Sound.enhanced /resource:"..\..\SceneCatalog.json",SceneCatalog.json /resource:"..\..\scripts\FixPhysx_SceneLauncher.ps1",FixPhysx_SceneLauncher.ps1 /resource:"..\..\scripts\ArkhamGOTY_Benchmark_Direct_TEST.ps1",ArkhamGOTY_Benchmark_Direct_TEST.ps1 /resource:"..\..\scripts\ArkhamCity_Benchmark.ps1",ArkhamCity_Benchmark.ps1 /resource:"..\..\scripts\BL2_StressScene.ps1",BL2_StressScene.ps1 /resource:"..\..\scripts\BL2_EnableEnhanced.ps1",BL2_EnableEnhanced.ps1 /resource:"..\..\scripts\ME_EnableEnhanced.ps1",ME_EnableEnhanced.ps1 /resource:"..\..\scripts\ME_TestMode3.ps1",ME_TestMode3.ps1 /resource:"..\..\scripts\Cryo_TestScene.ps1",Cryo_TestScene.ps1 /resource:"..\..\scripts\Mafia2_TestMode3.ps1",Mafia2_TestMode3.ps1 /resource:"..\GamePaths.ps1",GamePaths.ps1 /resource:"..\..\tools\PhysXCallCapture.cs",PhysXCallCapture.cs /resource:"..\..\scripts\Metro_TestScene.ps1",Metro_TestScene.ps1 /resource:"..\..\tools\me_glass_asset.ps1",me_glass_asset.ps1 /resource:"..\..\tools\me_quick_launch.ps1",me_quick_launch.ps1 /r:System.dll /r:System.Core.dll /r:System.Drawing.dll /r:System.Windows.Forms.dll /r:System.Web.Extensions.dll %RELEASEINFO% UnhobbleX.cs LaunchGuard.cs Benchmarks.cs BenchmarkVideo.cs RunExplanation.cs Games.cs Mafia2Profile.cs Cores.cs Scenes.cs Overlay.cs OverlayPicker.cs Modes.cs Shortcuts.cs MiniGame.cs
exit /b %errorlevel%
