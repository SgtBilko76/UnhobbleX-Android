# Metro_TestScene.ps1 - Metro 2033 / Metro: Last Light (original releases, not Redux) as test scenes: 1920 x 1080 window, Advanced PhysX on.
# Routes (SceneCatalog.json):
#   benchmark    the game's own benchmark tool (metro2033benchmark.exe "Run Benchmark" / MetroLLbenchmark.exe "Run Selected") is started and
#                clicked; it launches the game through OpenAutomate. Results land in Documents\4A Games\<game>\Benchmark and are kept.
#   map:<name>   Last Light only: MetroLL.exe -map <name> loads that level directly at its start checkpoint (Metro 2033's retail build
#                ignores -map: it stops on the logo screen, so 2033 offers only its benchmark).
# Backed up first and restored (verified by hash) after the game closes:
#   user.cfg     (LocalAppData\4A Games\...) r_fullscreen off, 1920 x 1080, ph_advanced_physX 1; the game rewrites it on exit.
#   saves        auto_save and the chapter *.player files: a level load autosaves over the player's Continue point.
#   game folder  physx_par.txt ('0' = start in Off), par_window.txt (titled window at 20,20), par_bgactive.txt (background mode, below),
#                frontline.mbcfg (2033 benchmark: 1 run, PhysX on).
# A "Previous launch was unsuccessful. Start in safe mode?" prompt (after a forced close) is answered No.
# Background mode (default; -Foreground turns it off): the game opens behind the window in use without taking the focus, and keeps rendering
# while another program is in front (Last Light otherwise stops rendering then, while its physics and benchmark clock run on). See loader/par_bg.c.
param(
    [Parameter(Mandatory = $true)][ValidateSet('Metro2033', 'MetroLL')][string]$Game,
    [Parameter(Mandatory = $true)][string]$GameDirectory,
    [ValidateSet('window1080','window720','fullscreen')][string]$DisplayMode='window1080',
    [string]$Route = 'benchmark',
    [ValidateRange(0, 3600)][int]$Seconds = 180,
    [ValidateSet('off', 'exact', 'enhanced')][string]$StartMode = 'exact',
    [switch]$Foreground,
    [switch]$DryRun,
    [string]$RestoreOnly
)
$UxRoot=if((Split-Path $PSScriptRoot -Leaf) -eq 'scripts'){Split-Path $PSScriptRoot}else{$PSScriptRoot}   # repo root in the source tree; the extracted copy keeps everything flat
$ErrorActionPreference = 'Stop'
. (Join-Path $UxRoot 'tools\SceneDisplay.ps1')
$display=Get-UnhobbleXSceneDisplay -Mode $DisplayMode
if(!$display.Windowed){$Foreground=$true}
$dir = [IO.Path]::GetFullPath($GameDirectory)
$is2033 = $Game -eq 'Metro2033'
$exeName = if ($is2033) { 'metro2033.exe' } else { 'MetroLL.exe' }
$benchName = if ($is2033) { 'metro2033benchmark.exe' } else { 'MetroLLbenchmark.exe' }
$runButton = if ($is2033) { 'Run Benchmark' } else { 'Run Selected' }
$docs = Join-Path ([Environment]::GetFolderPath('MyDocuments')) $(if ($is2033) { '4A Games\metro 2033' } else { '4A Games\Metro LL' })
$local = Join-Path ([Environment]::GetFolderPath('LocalApplicationData')) $(if ($is2033) { '4A Games\Metro 2033' } else { '4A Games\Metro LL' })
$runRoot = Join-Path ([Environment]::GetFolderPath('LocalApplicationData')) 'UnhobbleX\metro-scenes'
trap {                                                                     # the panel shows only the last lines; keep the full error
    try { New-Item -ItemType Directory -Force -Path $runRoot | Out-Null
          ("$(Get-Date -Format s) $($_.Exception.Message)`r`n$($_.InvocationInfo.PositionMessage)`r`n$($_.ScriptStackTrace)") | Set-Content -LiteralPath (Join-Path $runRoot 'last-error.txt') } catch { }
    break
}

Add-Type -ReferencedAssemblies Accessibility @"
using System; using System.Text; using System.Collections.Generic; using System.Runtime.InteropServices;
public static class MetroWin {
  delegate bool EnumProc(IntPtr h, IntPtr l);
  [DllImport("user32.dll")] static extern bool EnumWindows(EnumProc cb, IntPtr l);
  [DllImport("user32.dll")] static extern bool EnumChildWindows(IntPtr p, EnumProc cb, IntPtr l);
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern int GetWindowText(IntPtr h, StringBuilder s, int n);
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern int GetClassName(IntPtr h, StringBuilder s, int n);
  [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
  [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr h);
  [DllImport("user32.dll")] static extern bool PostMessage(IntPtr h, uint m, IntPtr w, IntPtr l);   // posted: the tool's click handler blocks until the game exits
  static string Text(IntPtr h) { var t = new StringBuilder(256); GetWindowText(h, t, 256); return t.ToString().Replace("&", ""); }   // "&" = mnemonic marker
  static string Class(IntPtr h) { var c = new StringBuilder(128); GetClassName(h, c, 128); return c.ToString(); }
  static List<IntPtr> Buttons(IntPtr parent) {
    var r = new List<IntPtr>();
    EnumChildWindows(parent, (h, l) => { if (Class(h).IndexOf("BUTTON", StringComparison.OrdinalIgnoreCase) >= 0) r.Add(h); return true; }, IntPtr.Zero);
    return r;
  }
  // Clicks the button with this caption in any visible top-level window of the process (the benchmark tools: Win32 and WinForms buttons).
  public static bool Click(uint pid, string caption) {
    bool done = false;
    EnumWindows((h, l) => { uint p; GetWindowThreadProcessId(h, out p);
      if (p == pid && IsWindowVisible(h)) foreach (var b in Buttons(h)) if (Text(b) == caption) { PostMessage(b, 0xF5, IntPtr.Zero, IntPtr.Zero); done = true; return false; }
      return true; }, IntPtr.Zero);
    return done;
  }
  // The safe-mode question is a two-button message box (Yes / No, localised): press the second button = No.
  public static bool AnswerNo(uint pid) {
    bool done = false;
    EnumWindows((h, l) => { uint p; GetWindowThreadProcessId(h, out p);
      if (p == pid && IsWindowVisible(h) && Class(h) == "#32770") { var b = Buttons(h); if (b.Count == 2) { PostMessage(b[1], 0xF5, IntPtr.Zero, IntPtr.Zero); done = true; return false; } }
      return true; }, IntPtr.Zero);
    return done;
  }
  [DllImport("user32.dll")] static extern IntPtr SendMessage(IntPtr h, uint m, IntPtr w, IntPtr l);
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern IntPtr SendMessage(IntPtr h, uint m, IntPtr w, string l);
  [DllImport("user32.dll")] static extern bool IsWindowEnabled(IntPtr h);
  static List<IntPtr> Kids(IntPtr parent) { var r = new List<IntPtr>(); EnumChildWindows(parent, (h, l) => { r.Add(h); return true; }, IntPtr.Zero); return r; }
  // Last Light's tool starts with an empty preset list and everything disabled.  Its last enabled caption-less button adds a preset ("Preset 0"), which enables the
  // options and the run buttons; then the runs box gets "1" and Advanced PhysX is clicked (a new preset has it off).  Returns null when done, else what is missing.
  [StructLayout(LayoutKind.Sequential)] struct Rect { public int Left,Top,Right,Bottom; }
  [DllImport("user32.dll")] static extern bool GetWindowRect(IntPtr h,out Rect r);
  [DllImport("user32.dll")] static extern IntPtr GetParent(IntPtr h);
  [DllImport("user32.dll")] static extern int GetDlgCtrlID(IntPtr h);
  [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern IntPtr SendMessage(IntPtr h,uint m,IntPtr w,StringBuilder l);
  [DllImport("oleacc.dll")] static extern int AccessibleObjectFromWindow(IntPtr window,uint objectId,ref Guid iid,[MarshalAs(UnmanagedType.Interface)] out Accessibility.IAccessible accessible);
  static int Checked(IntPtr window) {
    // WinForms owner-drawn checkboxes don't expose their Checked property via
    // BM_GETCHECK. Read the same accessibility state exposed to the user.
    Accessibility.IAccessible accessible=null;Guid iid=new Guid("618736E0-3C3D-11CF-810C-00AA00389B71");
    try {
      if(AccessibleObjectFromWindow(window,unchecked((uint)-4),ref iid,out accessible)!=0 || accessible==null)return -1;
      return (Convert.ToInt32(accessible.get_accState(0))&0x10)!=0?1:0;
    } catch {return -1;}
    finally {if(accessible!=null && Marshal.IsComObject(accessible))Marshal.ReleaseComObject(accessible);}
  }
  static void NotifySelection(IntPtr control,int notification) {
    IntPtr command=(IntPtr)((GetDlgCtrlID(control)&0xffff)|(notification<<16));
    // CB_SETCURSEL updates the native display but does not fire the managed
    // event that commits Last Light's preset. WinForms control IDs can exceed
    // 16 bits, so mask the ID before packing the notification's high word.
    SendMessage(GetParent(control),0x0111,command,control);
  }
  public static string PrepareLastLight(IntPtr main, int width, int height) { return PreparePreset(main,width,height,false); }
  public static string Prepare2033(IntPtr main, int width, int height) { return PreparePreset(main,width,height,true); }
  static string PreparePreset(IntPtr main, int width, int height, bool metro2033) {
    IntPtr add = IntPtr.Zero, list = IntPtr.Zero, runs = IntPtr.Zero, physx = IntPtr.Zero;
    foreach (var k in Kids(main)) {
      string c = Class(k), t = Text(k);
      if (c.Contains("BUTTON") && t.Length == 0 && IsWindowEnabled(k)) add = k;
      else if (c.Contains("LISTBOX")) list = k;
      else if (c.Contains("EDIT") && runs == IntPtr.Zero) runs = k;
      else if (c.Contains("BUTTON") && (t == "Advanced PhysX" || t == "Enable advanced PhysX")) physx = k;
    }
    if (add == IntPtr.Zero || list == IntPtr.Zero || runs == IntPtr.Zero || physx == IntPtr.Zero) return "the preset controls were not found";
    // Metro 2033 has enabled Open and New icon buttons when the list is empty.
    // New is aligned with the top of the list; don't rely on child/Z order.
    if(metro2033) {
      Rect lr;GetWindowRect(list,out lr);int best=int.MaxValue;
      foreach(var k in Kids(main))if(Class(k).Contains("BUTTON") && Text(k).Length==0 && IsWindowEnabled(k)) {
        Rect r;GetWindowRect(k,out r);
        if(r.Left<lr.Right)continue;
        int distance=Math.Abs(r.Top-lr.Top)*10+Math.Abs(r.Left-lr.Right);
        if(distance<best){best=distance;add=k;}
      }
    }
    if ((int)SendMessage(list, 0x018B, IntPtr.Zero, IntPtr.Zero) == 0) PostMessage(add, 0xF5, IntPtr.Zero, IntPtr.Zero);     // LB_GETCOUNT
    for (int i = 0; i < 50 && (int)SendMessage(list, 0x018B, IntPtr.Zero, IntPtr.Zero) == 0; i++) System.Threading.Thread.Sleep(100);
    if ((int)SendMessage(list, 0x018B, IntPtr.Zero, IntPtr.Zero) == 0) return "no preset could be added";
    if((int)SendMessage(list,0x0188,IntPtr.Zero,IntPtr.Zero)<0) { // LB_GETCURSEL / LB_SETCURSEL, LBN_SELCHANGE
      SendMessage(list,0x0186,IntPtr.Zero,IntPtr.Zero);
      NotifySelection(list,1);
    }
    for (int i = 0; i < 50 && !IsWindowEnabled(physx); i++) System.Threading.Thread.Sleep(100);
    if(!IsWindowEnabled(physx) || !IsWindowEnabled(runs))return "preset options remained disabled";
    SendMessage(runs, 0x000C, IntPtr.Zero, "1");                                                                                // WM_SETTEXT
    if(Checked(physx)<0)return "Advanced PhysX check state could not be read";
    if(Checked(physx)!=1) {
      PostMessage(physx, 0xF5, IntPtr.Zero, IntPtr.Zero);
      for(int i=0;i<50 && Checked(physx)!=1;i++)System.Threading.Thread.Sleep(100);
    }
    if(Checked(physx)!=1)return "Advanced PhysX could not be enabled";
    return SelectResolution(main,width,height);
  }
  // The combo box right of a label (the tools lay them out in rows): the item whose text is `item` is selected the way a click would (CBN_SELCHANGE).
  static IntPtr ComboBeside(IntPtr main,string label) {
    IntPtr found=IntPtr.Zero, combo=IntPtr.Zero;
    foreach(var k in Kids(main)) if(Class(k).Contains("STATIC") && string.Equals(Text(k).Trim().TrimEnd(':'),label,StringComparison.OrdinalIgnoreCase)) found=k;
    if(found==IntPtr.Zero)return IntPtr.Zero;
    Rect lr; GetWindowRect(found,out lr); int best=int.MaxValue;
    foreach(var k in Kids(main)) if(Class(k).Contains("COMBOBOX")) {
      Rect r; GetWindowRect(k,out r); if(r.Left<lr.Left)continue;
      int distance=Math.Abs(r.Top-lr.Top)*10+Math.Abs(r.Left-lr.Right);
      if(distance<best){best=distance;combo=k;}
    }
    return best<200?combo:IntPtr.Zero;
  }
  static string ComboText(IntPtr combo,int index) { var t=new StringBuilder(256); SendMessage(combo,0x0148,(IntPtr)index,t); return t.ToString().Trim(); }
  public static string SelectOption(IntPtr main,string label,string item) {
    IntPtr combo=ComboBeside(main,label);
    if(combo==IntPtr.Zero)return label+" selector not found";
    for(int i=0;i<30 && !IsWindowEnabled(combo);i++)System.Threading.Thread.Sleep(100);
    if(!IsWindowEnabled(combo))return label+" selector is disabled";
    int count=(int)SendMessage(combo,0x0146,IntPtr.Zero,IntPtr.Zero), index=-1;
    for(int i=0;i<count;i++) if(string.Equals(ComboText(combo,i),item,StringComparison.OrdinalIgnoreCase)){index=i;break;}
    if(index<0)return label+" has no '"+item+"' choice";
    if((int)SendMessage(combo,0x0147,IntPtr.Zero,IntPtr.Zero)!=index){SendMessage(combo,0x014E,(IntPtr)index,IntPtr.Zero);NotifySelection(combo,1);}
    for(int i=0;i<20 && (int)SendMessage(combo,0x0147,IntPtr.Zero,IntPtr.Zero)!=index;i++)System.Threading.Thread.Sleep(100);
    return (int)SendMessage(combo,0x0147,IntPtr.Zero,IntPtr.Zero)==index?null:label+" did not keep '"+item+"'";
  }
  public static string SetChecked(IntPtr main,string caption) {
    IntPtr box=IntPtr.Zero;
    foreach(var k in Kids(main)) if(Class(k).Contains("BUTTON") && Text(k)==caption) box=k;
    if(box==IntPtr.Zero)return caption+" box not found";
    for(int i=0;i<30 && !IsWindowEnabled(box);i++)System.Threading.Thread.Sleep(100);
    if(!IsWindowEnabled(box))return caption+" box is disabled";
    if(Checked(box)<0)return caption+" check state could not be read";
    if(Checked(box)!=1){PostMessage(box,0xF5,IntPtr.Zero,IntPtr.Zero);for(int i=0;i<50 && Checked(box)!=1;i++)System.Threading.Thread.Sleep(100);}
    return Checked(box)==1?null:caption+" could not be turned on";
  }
  // Fullscreen scenes: every option of the tool's preset at its top choice (DirectX 11 first: it enables the DirectX 11 options).  Metro 2033's tool can keep its
  // Tesselation box disabled under DirectX 11 (seen on an RTX 3090): then it stays off, and Skipped says so.
  public static string Skipped;
  public static string MaxGraphics(IntPtr main,bool metro2033) {
    Skipped=null;
    string[][] steps=metro2033
      ? new[]{new[]{"DirectX","DirectX 11"},new[]{"Quality","Very High"},new[]{"Antialiasing","MSAA 4X"},new[]{"Texture filtering","AF 16X"},new[]{"DOF"},new[]{"Tesselation"}}
      : new[]{new[]{"DirectX","DirectX 11"},new[]{"Quality","Very High"},new[]{"Texture filtering","AF 16X"},new[]{"Motion blur","Normal"},new[]{"Tesselation","Very High"},new[]{"SSAA"}};
    foreach(var s in steps){
      string problem=s.Length==2?SelectOption(main,s[0],s[1]):SetChecked(main,s[0]);
      if(problem!=null && metro2033 && s[0]=="Tesselation" && problem.EndsWith("disabled")){Skipped="tessellation (the tool keeps it disabled)";continue;}
      if(problem!=null)return problem;
    }
    return null;
  }
  public static string SelectResolution(IntPtr main,int width,int height) {
    IntPtr resolutionLabel=IntPtr.Zero, resolution=IntPtr.Zero;
    foreach(var k in Kids(main)) if(string.Equals(Text(k).Trim().TrimEnd(':'),"Resolution",StringComparison.OrdinalIgnoreCase) && Class(k).Contains("STATIC")) resolutionLabel=k;
    if(resolutionLabel==IntPtr.Zero)return "resolution label not found";
    Rect lr; GetWindowRect(resolutionLabel,out lr); int best=int.MaxValue;
    foreach(var k in Kids(main)) if(Class(k).Contains("COMBOBOX")) {
      Rect r; GetWindowRect(k,out r); int distance=Math.Abs(r.Top-lr.Top)*10+Math.Abs(r.Left-lr.Right);
      if(distance<best){best=distance;resolution=k;}
    }
    if(resolution==IntPtr.Zero)return "resolution selector not found";
    if(!IsWindowEnabled(resolution))return "resolution selector is disabled; select a benchmark preset first";
    int count=(int)SendMessage(resolution,0x0146,IntPtr.Zero,IntPtr.Zero), selected=-1;
    var available=new List<string>();
    for(int i=0;i<count;i++) {
      var text=new StringBuilder(256);SendMessage(resolution,0x0148,(IntPtr)i,text);
      available.Add(text.ToString());
      var match=System.Text.RegularExpressions.Regex.Match(text.ToString(),@"(\d+)\D+(\d+)");
      if(match.Success && int.Parse(match.Groups[1].Value)==width && int.Parse(match.Groups[2].Value)==height){selected=i;break;}
    }
    if(selected<0)return "selected resolution is unavailable: "+width+"x"+height+" (listed modes: "+string.Join(", ",available.ToArray())+")";
    SendMessage(resolution,0x014E,(IntPtr)selected,IntPtr.Zero);
    NotifySelection(resolution,1);
    return null;
  }
}
"@

function Hash($path) {
    $sha = [Security.Cryptography.SHA256]::Create(); $fs = [IO.File]::OpenRead($path)
    try { [BitConverter]::ToString($sha.ComputeHash($fs)).Replace('-', '') } finally { $fs.Dispose(); $sha.Dispose() }
}
# A game Steam relaunched can refuse every handle to itself (OpenProcess: access denied, seen with Metro 2033), and once it has exited
# it can linger with no threads while another process holds it. HasExited then reads $null and WaitForExit throws, so liveness comes
# from the thread list (no handle needed) and waits poll.
function Alive($p) {
    $q = Get-Process -Id $p.Id -ErrorAction SilentlyContinue
    if (-not $q) { return $false }
    $exited = $q.HasExited
    if ($null -ne $exited) { return -not $exited }
    return $q.Threads.Count -gt 0
}
function Observe-GameWindow($p) {
    try { $p.Refresh(); if ($p.MainWindowHandle -ne [IntPtr]::Zero) { $script:gameHadWindow = $true } } catch { }
}
function Test-StartupHandoff([bool]$hadWindow, [double]$elapsedSeconds) {
    # Steam's bootstrap exits before it creates a game window. A short, real
    # game session is a completed session, not a bootstrap to wait a minute for.
    return -not $hadWindow -and $elapsedSeconds -lt 90
}
function Wait-Exit($p, [int]$ms, [switch]$ObserveGame) {
    $until = if($ms -lt 0){[DateTime]::MaxValue}else{(Get-Date).AddMilliseconds($ms)}
    while ((Get-Date) -lt $until) { if (-not (Alive $p)) { return $true }; if ($ObserveGame) { Observe-GameWindow $p }; Start-Sleep -Milliseconds 250 }
    return -not (Alive $p)
}
function Live([string]$name) { @(Get-Process -Name ([IO.Path]::GetFileNameWithoutExtension($name)) -ErrorAction SilentlyContinue | Where-Object { Alive $_ }) }
function Stop-All {
    foreach ($p in @(Live $exeName) + @(Live $benchName)) {
        try { [void]$p.CloseMainWindow(); if (-not (Wait-Exit $p 10000)) { Stop-Process -Id $p.Id -Force; [void](Wait-Exit $p 10000) } } catch { }
    }
}
# Save folders: 2033 keeps them directly in Documents\4A Games\metro 2033, Last Light in a per-Steam-account subfolder. user.cfg likewise.
function Save-Dirs { if ($is2033) { @($docs) | Where-Object { Test-Path -LiteralPath $_ } } else { @(Get-ChildItem -LiteralPath $docs -Directory -ErrorAction SilentlyContinue | Where-Object { $_.Name -ne 'Benchmark' } | ForEach-Object FullName) } }
function Cfg-Files { if ($is2033) { @(Join-Path $local 'user.cfg') } else { @(Get-ChildItem -LiteralPath $local -Directory -ErrorAction SilentlyContinue | ForEach-Object { Join-Path $_.FullName 'user.cfg' }) } }

function Restore-Run($run) {
    $manifest = Get-Content -Raw -LiteralPath (Join-Path $run 'manifest.json') | ConvertFrom-Json
    if ((Live $exeName).Count) { throw "Close $exeName before restoring." }
    $verified = 0
    foreach ($entry in $manifest.files) {
        for ($attempt = 0; ; ++$attempt) {                                  # handles can outlive the process briefly
            try {
                if ($entry.existed) { Copy-Item -LiteralPath (Join-Path $run $entry.backup) -Destination $entry.path -Force }
                elseif (Test-Path -LiteralPath $entry.path) { Remove-Item -LiteralPath $entry.path -Force }
                break
            } catch { if ($attempt -ge 9) { throw }; Start-Sleep -Milliseconds 300 }
        }
        if ($entry.existed) { if ((Hash $entry.path) -ne $entry.sha256) { throw "Restored file does not match its backup: $($entry.path)" } }
        elseif (Test-Path -LiteralPath $entry.path) { throw "Could not remove the added file: $($entry.path)" }
        ++$verified
    }
    foreach ($saveDir in $manifest.saveDirs) {                              # saves the run created (a new chapter .player) are removed
        $known = @($manifest.files | ForEach-Object { $_.path })
        foreach ($f in @(Get-ChildItem -LiteralPath $saveDir -File -ErrorAction SilentlyContinue)) {
            if ($known -notcontains $f.FullName -and $f.Name -ne 'steam_autocloud.vdf') { Remove-Item -LiteralPath $f.FullName -Force; ++$verified }
        }
    }
    Write-Output "Restored and verified $verified files (saves, user.cfg, game folder)."
}

if ($RestoreOnly) { Restore-Run ([IO.Path]::GetFullPath($RestoreOnly)); exit 0 }
$exe = Join-Path $dir $exeName
if (-not (Test-Path -LiteralPath $exe -PathType Leaf)) { throw "$exeName not found in $dir" }
$map = $null
if ($Route -eq 'benchmark') {
    if (-not (Test-Path -LiteralPath (Join-Path $dir $benchName) -PathType Leaf)) { throw "$benchName not found in $dir" }
} elseif ($Route -match '^map:([a-z0-9_]+)$') {
    if ($is2033) { throw 'Metro 2033 ignores -map; only its benchmark is available as a test scene.' }
    $map = $Matches[1]
} else { throw "Unsupported Metro route: $Route" }
if ((Live $exeName).Count -or (Live $benchName).Count) { throw "Close $exeName before starting the test scene." }

$gameFiles = @('physx_par.txt', 'par_enhanced.txt', 'par_window.txt', 'par_bgactive.txt', 'physx_loader.log') + $(if ($is2033 -and -not $map) { @('frontline.mbcfg') } else { @() })
$targets = @($gameFiles | ForEach-Object { Join-Path $dir $_ }) + @(Cfg-Files)
foreach ($saveDir in Save-Dirs) { $targets += @(Get-ChildItem -LiteralPath $saveDir -File | Where-Object { $_.Name -ne 'steam_autocloud.vdf' } | ForEach-Object FullName) }
if ($DryRun) {
    [pscustomobject]@{ Game = $Game; Directory = $dir; Route = $Route; Command = $(if ($map) { "$exeName -map $map" } else { "$benchName, $runButton" })
        Window = $display.Label
        StartMode = $StartMode; Seconds = $Seconds; FilesBackedUpAndRestored = $targets.Count; SaveFolders = ((Save-Dirs) -join '; ') }
    exit 0
}

$run = Join-Path $runRoot ((Get-Date -Format 'yyyyMMdd-HHmmss') + '-' + $Game)
New-Item -ItemType Directory -Force -Path $run | Out-Null
$i = 0
$files = foreach ($path in $targets) {
    $existed = Test-Path -LiteralPath $path; $backup = '{0:D3}-{1}' -f (++$i), [IO.Path]::GetFileName($path)
    if ($existed) { Copy-Item -LiteralPath $path -Destination (Join-Path $run $backup) }
    [pscustomobject]@{ path = $path; existed = $existed; backup = $backup; sha256 = $(if ($existed) { Hash $path } else { $null }) }
}
@{ game = $Game; directory = $dir; files = @($files); saveDirs = @(Save-Dirs) } | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath (Join-Path $run 'manifest.json')
Write-Output "Backup: $run (restore by hand with: Metro_TestScene.ps1 -Game $Game -GameDirectory `"$dir`" -RestoreOnly `"$run`")"

$resultsDir = Join-Path $docs 'Benchmark'
$before = @(Get-ChildItem -LiteralPath $resultsDir -Directory -ErrorAction SilentlyContinue | ForEach-Object Name)
$proc = $null; $tool = $null
try {
    foreach ($cfg in Cfg-Files) {
        if (-not (Test-Path -LiteralPath $cfg)) { continue }
        $keep = Get-Content -LiteralPath $cfg | Where-Object { $_ -notmatch '^(r_fullscreen|r_res_hor|r_res_vert|ph_advanced_physX)\s' }
        Set-Content -LiteralPath $cfg -Value ($keep + @($(if($display.Windowed){'r_fullscreen off'}else{'r_fullscreen on'}),("r_res_hor "+$display.Width),("r_res_vert "+$display.Height),'ph_advanced_physX 1')) -Encoding ascii
    }
    if ($StartMode -eq 'off') { Set-Content -LiteralPath (Join-Path $dir 'physx_par.txt') -Value '0' -Encoding ascii }
    if ($StartMode -eq 'enhanced') { [IO.File]::WriteAllText((Join-Path $dir 'par_enhanced.txt'), '') }   # Last Light: the loader starts in Enhanced (mode 3)
    if($display.Windowed){Set-Content -LiteralPath (Join-Path $dir 'par_window.txt') -Value '20 20' -Encoding ascii}
    else{[IO.File]::Delete((Join-Path $dir 'par_window.txt'))}
    $bgFile = Join-Path $dir 'par_bgactive.txt'
    if ($Foreground) { Remove-Item -LiteralPath $bgFile -ErrorAction SilentlyContinue } else { [IO.File]::WriteAllText($bgFile, '') }
    $where = if ($Foreground -or (Test-Path -LiteralPath (Join-Path $dir 'par_frontlaunch.txt'))) { 'window in front' } else { 'window in the background' }
    if (-not (Get-Process steam -ErrorAction SilentlyContinue)) {               # without Steam the game restarts itself through Steam (the benchmark tool then loses it)
        $steamExe = try { (Get-ItemProperty -LiteralPath 'HKCU:\Software\Valve\Steam').SteamExe } catch { $null }
        if ($steamExe -and (Test-Path -LiteralPath $steamExe)) {
            Write-Output 'Starting Steam first...'
            Start-Process -FilePath $steamExe -ArgumentList '-silent'
            for ($t = 0; $t -lt 90 -and -not (Get-Process steamwebhelper -ErrorAction SilentlyContinue); $t++) { Start-Sleep -Seconds 1 }
            Start-Sleep -Seconds 10
        }
    }
    if ($map) {
        $proc = Start-Process -FilePath $exe -ArgumentList '-map', $map -WorkingDirectory $dir -PassThru
        Write-Output "Metro: Last Light started at level $map ($($display.Label), Advanced PhysX, mode $StartMode). $(if($Seconds){"Closes after $Seconds s."}else{'Auto-close off; close the game when finished.'})"
    } else {
        $mbcfg = Join-Path $dir 'frontline.mbcfg'
        if ($is2033 -and (Test-Path -LiteralPath $mbcfg)) {
            $xml = [IO.File]::ReadAllText($mbcfg) -replace '<runs>\d+</runs>', '<runs>1</runs>' -replace '<physx>\w+</physx>', '<physx>True</physx>'
            $xml=$xml -replace '<res_w>\d+</res_w>',("<res_w>"+$display.Width+"</res_w>") -replace '<res_h>\d+</res_h>',("<res_h>"+$display.Height+"</res_h>")
            if(!$display.Windowed){                                           # fullscreen: the tool's top choices (DirectX 11, Very High, MSAA 4X, AF 16X, tessellation, DOF)
                $xml=$xml -replace '<dx_api>\d+</dx_api>','<dx_api>2</dx_api>' -replace '<quality>\d+</quality>','<quality>3</quality>' -replace '<antialiasing>\d+</antialiasing>','<antialiasing>1</antialiasing>' -replace '<texture_filtering>\d+</texture_filtering>','<texture_filtering>1</texture_filtering>' -replace '<tesselation>\w+</tesselation>','<tesselation>True</tesselation>' -replace '<dof>\w+</dof>','<dof>True</dof>'
            }
            [IO.File]::WriteAllText($mbcfg, $xml)
        }
        $tool = Start-Process -FilePath (Join-Path $dir $benchName) -WorkingDirectory $dir -PassThru
        for ($t = 0; $t -lt 60 -and $tool.MainWindowHandle -eq [IntPtr]::Zero; $t++) { Start-Sleep -Milliseconds 500; $tool.Refresh() }
        Start-Sleep -Seconds 2
        if (-not $is2033) {
            $problem = [MetroWin]::PrepareLastLight($tool.MainWindowHandle,$display.Width,$display.Height)
            if ($problem) { throw "Metro: Last Light benchmark tool: $problem." }
            Write-Output 'Benchmark preset added: 1 run, Advanced PhysX on.'
            if (!$display.Windowed) {
                $problem = [MetroWin]::MaxGraphics($tool.MainWindowHandle, $false)
                if ($problem) { throw "Metro: Last Light benchmark tool: $problem." }
                Write-Output 'Fullscreen: highest graphics settings for this run (DirectX 11, Very High, SSAA, AF 16X, Very High tessellation, normal motion blur).'
            }
        } else {
            $problem=[MetroWin]::Prepare2033($tool.MainWindowHandle,$display.Width,$display.Height)
            if($problem){throw "Metro 2033 benchmark tool: $problem."}
            if(!$display.Windowed){
                $problem=[MetroWin]::MaxGraphics($tool.MainWindowHandle,$true)
                if($problem){throw "Metro 2033 benchmark tool: $problem."}
                Write-Output ('Fullscreen: highest graphics settings for this run (DirectX 11, Very High, MSAA 4X, AF 16X, depth of field, tessellation)'+$(if([MetroWin]::Skipped){'; not available: '+[MetroWin]::Skipped}else{''})+'.')
            }
        }
        $clicked = $false
        for ($t = 0; $t -lt 60 -and -not $clicked; $t++) { Start-Sleep -Milliseconds 500; $clicked = [MetroWin]::Click([uint32]$tool.Id, $runButton) }
        if (-not $clicked) { throw "Could not find the benchmark tool's '$runButton' button." }
        Write-Output "Benchmark tool started ('$runButton' pressed); waiting for the game..."
        for ($t = 0; $t -lt 240 -and -not $proc; $t++) { Start-Sleep -Milliseconds 500; $proc = @(Live $exeName) | Select-Object -First 1 }
        if (-not $proc) { throw 'The benchmark tool did not start the game.' }
        Write-Output "Built-in benchmark running ($where, Advanced PhysX, mode $StartMode). $(if($Seconds){"Closes when the run ends or after $Seconds s."}else{'Auto-close off; the game can still exit when its built-in benchmark finishes.'})"
    }
    $deadline = (Get-Date).AddSeconds($Seconds)
    while ($true) {
        $startedAt = Get-Date
        $script:gameHadWindow = $false
        for ($t = 0; $t -lt 30; $t++) { Observe-GameWindow $proc; if ([MetroWin]::AnswerNo([uint32]$proc.Id)) { Write-Output 'Answered the safe-mode question with No.'; break }; if (-not (Alive $proc)) { break }; Start-Sleep -Milliseconds 500 }
        $waitMilliseconds=if($Seconds -eq 0){-1}else{[int][Math]::Max(0, ($deadline - (Get-Date)).TotalMilliseconds)}
        if (-not (Wait-Exit $proc $waitMilliseconds -ObserveGame)) {
            Write-Output 'Time limit reached; closing the game.'
            [void]$proc.CloseMainWindow()
            if (-not (Wait-Exit $proc 15000)) { Stop-Process -Id $proc.Id -Force -ErrorAction SilentlyContinue; [void](Wait-Exit $proc 10000) }
            break
        }
        # Started while Steam is not running, the game starts Steam, quits, and Steam starts it again with the same arguments: follow that copy.
        $next = $null
        if (Test-StartupHandoff $script:gameHadWindow ((Get-Date) - $startedAt).TotalSeconds) {
            Write-Output 'Game startup exited before opening a window; waiting for Steam to relaunch it...'
            for ($t = 0; $t -lt 120 -and -not $next; $t++) { Start-Sleep -Milliseconds 500; $next = @(Live $exeName) | Where-Object { $_.Id -ne $proc.Id } | Select-Object -First 1 }
        }
        if (-not $next) { Write-Output 'The game exited.'; break }
        Write-Output 'Steam restarted the game; following the new process.'
        $proc = $next
    }
} finally {
    Write-Output 'Finishing scene; closing the benchmark tool and restoring settings...'
    Stop-All
    $log = Join-Path $dir 'physx_loader.log'
    if (Test-Path -LiteralPath $log) { Copy-Item -LiteralPath $log -Destination (Join-Path $run 'physx_loader.run.log') -ErrorAction SilentlyContinue }
    Restore-Run $run
    $new = @(Get-ChildItem -LiteralPath $resultsDir -Directory -ErrorAction SilentlyContinue | Where-Object { $before -notcontains $_.Name } | Sort-Object Name)
    if ($new.Count) {
        Write-Output "Benchmark results: $($new[-1].FullName)"
        $report = Join-Path $new[-1].FullName 'metro_report.html'                # Last Light's report lists the options the run used
        if (Test-Path -LiteralPath $report) {
            $text = [regex]::Replace([IO.File]::ReadAllText($report), '<[^>]+>', ' ')
            if ($text -match 'Options:\s*(.+?)\s*Run 0') { Write-Output ('Benchmark options: ' + ($Matches[1] -replace '\s+', ' ')) }
            if ($text -match 'Advanced PhysX:\s*Disabled') { Write-Output 'Warning: the benchmark ran with Advanced PhysX disabled.' }
            if ($text -match 'Average Framerate:\s*([\d.,]+)') { Write-Output "Average framerate: $($Matches[1])" }
        }
    }
    if ($env:UNHOBBLEX_SCENE_CLEANUP_RECEIPT) { [IO.File]::WriteAllText($env:UNHOBBLEX_SCENE_CLEANUP_RECEIPT, 'complete') }
}
