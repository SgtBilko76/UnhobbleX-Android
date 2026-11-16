// Games.cs - the embedded Games page: finds games and installs / updates / removes the UnhobbleX loader.
// Does by button what tools/install.ps1 does by script, for people who never open a terminal:
//   * games are found through the Steam library list (or a folder the user points at),
//   * the loader comes out of this exe (embedded by build.bat) or from a PhysXLoader.dll next to it,
//   * the game's own loader is kept once as PhysXLoader.dll.orig and put back by "Remove",
//   * the PhysX core the game will load is checked first, so an unsupported build is reported instead of silently doing nothing.
using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Text;
using System.Text.RegularExpressions;
using System.Windows.Forms;
using Microsoft.Win32;

namespace UnhobbleX
{
    public class GameDef
    {
        public string Name, SteamDir, Tail, Exe; public int AppId;
        public bool LocalCore;                      // the game ships its own PhysXCore.dll next to the loader (else: the installed PhysX runtime)
        public bool SystemLoader;                   // original install may have no local loader DLL
        public string RuntimeVersion = "2.8.3";
        public bool Cloth;                          // report whether this supported core threads cloth
        public string Args;                         // command line for "Start game" outside Steam
        public string Bundled;                      // the PhysX System Software installer that comes with the game, relative to the game folder
        public string Effects, EffectsPartial;      // what gets faster, in players' words (EffectsPartial: on a core where cloth stays single-threaded)
        public string Hint;                         // where the game's PhysX effects are switched on
    }

    public enum LoaderState { Missing, Original, Current, Outdated }

    public class GameInfo
    {
        public GameDef Def; public string Dir; public bool Steam;
        public LoaderState State; public bool HasBackup, Running;
        public bool CoreOk, RuntimeMissing; public string CoreText = "";
        public bool SetupIncomplete;
        public bool Partial;                        // supported core, but cloth stays single-threaded on it
        public int Effects = -1;                    // the game's PhysX effects setting: -1 not checked (no text config, or not written yet), 0 off, 1 on
        public string Working;                      // when unhobblex_working.txt was written (a step ran on several threads), or null
        public bool LastRunNoWork;                  // latest checked log did not confirm parallel work (diagnostic, not a fault)
        public string LoaderPath { get { return Path.Combine(Dir, "PhysXLoader.dll"); } }
    }

    public class NoBackupException : Exception { public NoBackupException(string m) : base(m) { } }

    public static class Installer
    {
        public static readonly GameDef[] Defs =
        {
            new GameDef { Name = "Borderlands 2", SteamDir = "Borderlands 2", Tail = @"Binaries\Win32", Exe = "Borderlands2.exe", AppId = 49520, LocalCore = true,
                          Effects = "liquids, goo and debris", Hint = "Video settings → PhysX Effects: Medium or High" },
            new GameDef { Name = "Metro 2033", SteamDir = "Metro 2033", Tail = "", Exe = "metro2033.exe", AppId = 43110, Bundled = @"install\PhysX_10.02.22_9.10.0222_SystemSoftware.exe",
                          Effects = "debris and particles", Hint = "Options → Advanced PhysX: on" },
            new GameDef { Name = "Metro: Last Light", SteamDir = "Metro Last Light", Tail = "", Exe = "MetroLL.exe", AppId = 43160, LocalCore = true, Cloth = true,
                          Effects = "debris, particles and cloth", Hint = "Options → Advanced PhysX: on" },
            new GameDef { Name = "Mafia II", SteamDir = "Mafia II", Tail = "pc", Exe = "mafia2.exe", AppId = 50130, Cloth = true, Bundled = @"..\3rd\PhysX_9.10.0513_SystemSoftware.msi",
                          Effects = "debris, particles and cloth", EffectsPartial = "debris and particles", Hint = "Options → Display → APEX PhysX: Medium or High" },
            new GameDef { Name = "Batman: Arkham Asylum GOTY", SteamDir = "Batman Arkham Asylum GOTY", Tail = "Binaries", Exe = "ShippingPC-BmGame.exe", AppId = 35140, SystemLoader = true, RuntimeVersion = "2.8.1", Cloth = true, Bundled = @"..\redist\PhysX_9.08.14_9.09.0814_SystemSoftware.exe",
                          Effects = "debris, particles and cloth", EffectsPartial = "debris and particles", Hint = "Options → Graphics → PhysX: Normal or High" },
            // its own 2.8.4 core in Binaries\Win32 (collision and SPH; docs/ARKHAM_CITY_AUDIT.md)
            new GameDef { Name = "Batman: Arkham City GOTY", SteamDir = "Batman Arkham City GOTY", Tail = @"Binaries\Win32", Exe = "BatmanAC.exe", AppId = 200260, LocalCore = true,
                          Effects = "debris, paper and smoke particles", Hint = "Launcher → Graphics → Hardware Accelerated PhysX: Normal or High" },
            // experimental: collision stage of the 2.8.0 fluid path (loader/par_280.c), opt-in, see docs/MIRRORS_EDGE_AUDIT.md
            new GameDef { Name = "Mirror's Edge (experimental)", SteamDir = "mirrors edge", Tail = "Binaries", Exe = "MirrorsEdge.exe", AppId = 17410, RuntimeVersion = "2.8.0",
                          Effects = "glass, debris and particle collision", Hint = "Options → PhysX: on" },
            // not on Steam (AppId 0): found through "Add a game folder…". The exe refuses to start without the launcher's -exec argument.
            new GameDef { Name = "Cryostasis Tech Demo", SteamDir = "", Tail = "", Exe = "cryostasis.exe", SystemLoader = true, RuntimeVersion = "2.7.3", Args = "-exec \"@g.benchmark 1\"", Bundled = @"PhysX\PhysX_8.11.18_SystemSoftware.exe",
                          Effects = "water and debris" },
        };
        public const string PhysXDownload = "https://www.nvidia.com/en-us/drivers/physx/physx-9-23-1019-driver/";
        const long CoreBl2 = 4318208, Core283New = 4788776, Core283Old = 3032416; const uint CoreBl2Crc = 0x986310DDu;
        const long CoreLastLight = 3421504; const uint CoreLastLightCrc = 0x31808860u;
        const long CoreArkhamCity = 3569000; const uint CoreArkhamCityCrc = 0x0048B81Fu;          // Arkham City GOTY's own 2.8.4.6 ("special\bm2-pcpatch")
        const long CoreArkham = 4113760; const uint CoreArkhamCrc = 0xE7E0E2FAu;
        const long CoreArkham58 = 5827112; const uint CoreArkham58Crc = 0xC20196E2u;                // 2.8.1.58 from PhysX 9.23.1019 (current NVIDIA drivers): collision stage only
        const long CoreArkham33 = 4543768; const uint CoreArkham33Crc = 0xAB09441Au;                // 2.8.1.33 from the PhysX 9.09.0814 that comes with the game: 2.8.1.51 moved
        const long Core283Metro = 3650912; const uint Core283MetroCrc = 0x2A41ECCEu;                // 2.8.3.31 from the PhysX 9.10.0222 that comes with Metro 2033
        const long CoreMirrors = 3933536; const uint CoreMirrorsCrc = 0x0BCF242Au;      // installed 2.8.0 runtime (PhysX System Software 9.10.0513)
        const long CoreMirrorsBundled = 2976848; const uint CoreMirrorsBundledCrc = 0xBC1603A1u;   // 2.8.0.7 shipped in the game's Binaries folder
        const long CoreCryo = 3724640; const uint CoreCryoCrc = 0xB46092B4u;                       // installed 2.7.3.50 runtime (Cryostasis; PhysX System Software 9.10.0513)
        const long CoreCryo28 = 4146456; const uint CoreCryo28Crc = 0x528B2226u;                   // 2.7.3.28: what the demo's bundled PhysX 8.11.18 installs (loader/par_273.h)
        const long CoreCryo57 = 5315112; const uint CoreCryo57Crc = 0x5C746EF9u;                   // 2.7.3.57 from PhysX 9.23.1019 (current NVIDIA drivers)
        const string AddedLoaderMarker = "PhysXLoader.dll.fixphysx-added";
        const string PinnedDir = "UnhobbleX_PhysX";     // loader/physx_loader.c takes <game>\UnhobbleX_PhysX\v<version>\PhysXCore.dll before the installed runtime

        // The PhysX installers the games bring along (GameDef.Bundled), told apart by size. Install unpacks the core for the game's PhysX version from the MSI
        // (inside an .exe it sits at MsiAt, MsiLen bytes long) into UnhobbleX_PhysX, so the game runs on the core it shipped with whatever PhysX System Software
        // is installed (or none). Support == null: UnhobbleX has no hook for that core yet, so nothing is unpacked (see WantsPin).
        class BundledPhysX { public long Size, MsiAt, MsiLen; public string Core; public long CoreSize; public uint CoreCrc; public string Support; }
        static readonly BundledPhysX[] Bundles =
        {
            new BundledPhysX { Size = 26978304, Core = "2.8.3.37", CoreSize = 3032416, CoreCrc = 0xB25965F1u, Support = "particles and cloth" },                  // Mafia II: PhysX 9.10.0513
            new BundledPhysX { Size = 35996952, MsiAt = 1543052, MsiLen = 34058760, Core = "2.7.3.28", CoreSize = CoreCryo28, CoreCrc = CoreCryo28Crc,              // Cryostasis demo: PhysX 8.11.18
                               Support = "particle collision, neighbour search and SPH passes threaded, exact helper speed-ups" },
            new BundledPhysX { Size = 34304352, MsiAt = 6152915, MsiLen = 27258376, Core = "2.8.3.31", CoreSize = Core283Metro, CoreCrc = Core283MetroCrc,            // Metro 2033: PhysX 9.10.0222
                               Support = "particle collision threaded" },
            new BundledPhysX { Size = 41212184, MsiAt = 6153046, MsiLen = 34131976, Core = "2.8.1.33", CoreSize = CoreArkham33, CoreCrc = CoreArkham33Crc,          // Arkham Asylum: PhysX 9.09.0814
                               Support = "particle collision and cloth threaded, UnhobbleX+ cloth preview" },
        };
        const string Marker = "physx_loader attach";       // log text every build of our loader contains

        // ---------------------------------------------------------------- our loader
        static byte[] loader; static bool loaderTried;
        static readonly object loaderGate=new object();

        // BL2's Enhanced effects run in the loader (loader/par_bl2_live.c).  They used to be an add-on mod for the BL2 mod SDK; one of those that is still installed would
        // take Mode 3 over from the loader, so Update removes it (BL2_EnableEnhanced.ps1 -Remove: only the marked bridge files; the SDK and other mods stay).
        public static bool Bl2BridgeInstalled(string gameDirectory)
        {
            try { return File.Exists(Path.Combine(gameDirectory, @"..\..\sdk_mods\unhobblex_effects\unhobblex.install.json")); } catch (Exception) { return false; }
        }
        public static byte[] OurLoader()
        {
            lock(loaderGate) {
            if (loaderTried) return loader;
            loaderTried = true;
            try
            {
                using (var s = Assembly.GetExecutingAssembly().GetManifestResourceStream("PhysXLoader.dll"))
                    if (s != null) { loader = new byte[s.Length]; int o = 0; while (o < loader.Length) { int n = s.Read(loader, o, loader.Length - o); if (n <= 0) break; o += n; } return loader; }
                string here = Path.GetDirectoryName(Assembly.GetExecutingAssembly().Location);
                foreach (var p in new[] { Path.Combine(here, "PhysXLoader.dll"), Path.Combine(here, @"..\..\loader\PhysXLoader.dll") })      // release zip / source clone
                    if (File.Exists(p)) { var b = File.ReadAllBytes(p); if (IsOurs(b)) { loader = b; return loader; } }
            }
            catch (Exception) { }
            return loader;
            }
        }

        public static bool IsOurs(byte[] file)
        {
            int n = Marker.Length;
            for (int i = 0; i + n <= file.Length; i++)
            {
                if (file[i] != (byte)Marker[0]) continue;
                int k = 1; while (k < n && file[i + k] == (byte)Marker[k]) k++;
                if (k == n) return true;
            }
            return false;
        }

        static bool Same(byte[] a, byte[] b)
        {
            if (a.Length != b.Length) return false;
            for (int i = 0; i < a.Length; i++) if (a[i] != b[i]) return false;
            return true;
        }

        public static uint Crc32(string path)
        {
            var tab = new uint[256];
            for (uint i = 0; i < 256; i++) { uint c = i; for (int k = 0; k < 8; k++) c = (c & 1) != 0 ? 0xEDB88320u ^ (c >> 1) : c >> 1; tab[i] = c; }
            uint crc = 0xFFFFFFFFu; var buf = new byte[1 << 16];
            using (var f = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.ReadWrite))
            { int n; while ((n = f.Read(buf, 0, buf.Length)) > 0) for (int i = 0; i < n; i++) crc = tab[(crc ^ buf[i]) & 0xFF] ^ (crc >> 8); }
            return ~crc;
        }

        public static int DefaultThreads() { return CpuTopology.DefaultThreadCount; }
        // 12 threads: Cryostasis measured about 6% faster than 8 (docs/CRYOSTASIS_AUDIT.md, Thread count); Metro 2033 lifted its 1% low 59 -> 66 fps
        // and Last Light's heavy benchmark stretch ran 2.61 -> 1.78 ms per 1k particles (docs/METRO_LAST_LIGHT_AUDIT.md); 16 added only noise
        public static int DefaultThreads(GameDef d)
        {
            bool twelve = d.Exe == "cryostasis.exe" || d.Exe == "MetroLL.exe" || d.Exe.Equals("metro2033.exe", StringComparison.OrdinalIgnoreCase);
            return twelve ? Math.Max(2, Math.Min(12, Environment.ProcessorCount)) : DefaultThreads();
        }

        // ---------------------------------------------------------------- where things are
        public static List<string> SteamLibraries()
        {
            var roots = new List<string>(); var libs = new List<string>();
            try { using (var k = Registry.CurrentUser.OpenSubKey(@"Software\Valve\Steam")) if (k != null) { var v = k.GetValue("SteamPath") as string; if (v != null) roots.Add(v.Replace('/', '\\')); } } catch (Exception) { }
            try { using (var b = RegistryKey.OpenBaseKey(RegistryHive.LocalMachine, RegistryView.Registry32)) using (var k = b.OpenSubKey(@"SOFTWARE\Valve\Steam")) if (k != null) { var v = k.GetValue("InstallPath") as string; if (v != null) roots.Add(v); } } catch (Exception) { }
            foreach (var r in roots)
            {
                AddUnique(libs, r);
                try
                {
                    string vdf = Path.Combine(r, @"steamapps\libraryfolders.vdf");
                    if (!File.Exists(vdf)) continue;
                    foreach (Match m in Regex.Matches(File.ReadAllText(vdf), "\"path\"\\s+\"([^\"]+)\"")) AddUnique(libs, m.Groups[1].Value.Replace(@"\\", @"\"));
                }
                catch (Exception) { }
            }
            return libs;
        }
        static void AddUnique(List<string> l, string p)
        {
            p = p.TrimEnd('\\');
            foreach (var x in l) if (string.Equals(x, p, StringComparison.OrdinalIgnoreCase)) return;
            l.Add(p);
        }

        static string SettingsFile { get { return Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData), @"UnhobbleX\folders.txt"); } }
        static string OldSettingsFile { get { return Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData), @"FixPh" + @"ysx\folders.txt"); } }   // name of the project until 2026-10-09
        public static List<string> CustomFolders()
        {
            var l = new List<string>();
            foreach (var file in new[] { SettingsFile, OldSettingsFile })
                try { if (File.Exists(file)) foreach (var s in File.ReadAllLines(file)) if (s.Trim().Length > 0) AddUnique(l, s.Trim()); } catch (Exception) { }
            return l;
        }
        public static void RememberFolder(string dir)
        {
            try { var l = CustomFolders(); AddUnique(l, dir); Directory.CreateDirectory(Path.GetDirectoryName(SettingsFile)); File.WriteAllLines(SettingsFile, l.ToArray()); } catch (Exception) { }
        }

        static bool IsGameDir(GameDef d, string dir)
        {
            try { return (d.SystemLoader || File.Exists(Path.Combine(dir, "PhysXLoader.dll"))) && File.Exists(Path.Combine(dir, d.Exe)); } catch (Exception) { return false; }
        }

        // A folder the user picked: the game folder itself, or the folder that holds the exe.
        public static GameInfo Identify(string folder)
        {
            folder = folder.TrimEnd('\\');
            foreach (var d in Defs)
                foreach (var c in new[] { folder, d.Tail.Length > 0 ? Path.Combine(folder, d.Tail) : folder })
                    if (IsGameDir(d, c)) return Inspect(new GameInfo { Def = d, Dir = c });
            return null;
        }

        // The folder (the root itself or its exe sub-folder) that holds this game, or null.
        static string FirstGameDir(GameDef d, List<string> roots)
        {
            foreach (var root in roots)
                foreach (var c in new[] { root, d.Tail.Length > 0 ? Path.Combine(root, d.Tail) : root })
                    if (IsGameDir(d, c)) return c;
            return null;
        }

        // Install folders that other stores and installers record, for games that are not in a Steam library: GOG (registry), Epic (launcher manifests),
        // the Windows uninstall list (disc and other installers) and the usual GOG/Epic library folders on every fixed drive.  Read only; the caller checks each
        // folder against the known games, so a folder that is not one of them is ignored.
        public static List<string> OtherStoreFolders()
        {
            var l = new List<string>();
            try
            {
                foreach (var view in new[] { RegistryView.Registry32, RegistryView.Registry64 })
                    using (var b = RegistryKey.OpenBaseKey(RegistryHive.LocalMachine, view))
                    {
                        using (var k = b.OpenSubKey(@"SOFTWARE\GOG.com\Games"))
                            if (k != null) foreach (var n in k.GetSubKeyNames())
                                try { using (var s = k.OpenSubKey(n)) { var p = s != null ? s.GetValue("path") as string : null; if (!string.IsNullOrEmpty(p)) AddUnique(l, p); } } catch (Exception) { }
                        using (var k = b.OpenSubKey(@"SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall"))
                            if (k != null) foreach (var n in k.GetSubKeyNames())
                                try { using (var s = k.OpenSubKey(n)) { var p = s != null ? s.GetValue("InstallLocation") as string : null; if (!string.IsNullOrEmpty(p) && Directory.Exists(p)) AddUnique(l, p); } } catch (Exception) { }
                    }
            }
            catch (Exception) { }
            try
            {
                string manifests = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.CommonApplicationData), @"Epic\EpicGamesLauncher\Data\Manifests");
                if (Directory.Exists(manifests))
                    foreach (var f in Directory.GetFiles(manifests, "*.item"))
                        try { var m = Regex.Match(File.ReadAllText(f), "\"InstallLocation\"\\s*:\\s*\"([^\"]+)\""); if (m.Success) AddUnique(l, m.Groups[1].Value.Replace(@"\\", @"\").Replace("/", @"\")); } catch (Exception) { }
            }
            catch (Exception) { }
            try
            {
                foreach (var drive in DriveInfo.GetDrives())
                {
                    if (drive.DriveType != DriveType.Fixed || !drive.IsReady) continue;
                    foreach (var rel in new[] { @"GOG Games", @"GOG Galaxy\Games", @"Program Files (x86)\GOG Galaxy\Games", @"Program Files\Epic Games", @"Epic Games", @"Games" })
                    {
                        string parent = Path.Combine(drive.RootDirectory.FullName, rel);
                        if (!Directory.Exists(parent)) continue;
                        try { foreach (var sub in Directory.GetDirectories(parent)) AddUnique(l, sub); } catch (Exception) { }
                    }
                }
            }
            catch (Exception) { }
            return l;
        }

        // One entry per supported game; Dir == null when it was not found.
        public static List<GameInfo> FindGames()
        {
            var res = new List<GameInfo>(); var libs = SteamLibraries(); var custom = CustomFolders(); var other = OtherStoreFolders();
            foreach (var d in Defs)
            {
                GameInfo g = null;
                if (d.AppId != 0) foreach (var lib in libs)
                {
                    string dir = Path.Combine(lib, @"steamapps\common", d.SteamDir, d.Tail).TrimEnd('\\');
                    if (IsGameDir(d, dir)) { g = new GameInfo { Def = d, Dir = dir, Steam = true }; break; }
                }
                if (g == null) foreach (var c in custom) if (IsGameDir(d, c)) { g = new GameInfo { Def = d, Dir = c }; break; }
                if (g == null) { string dir = FirstGameDir(d, other); if (dir != null) g = new GameInfo { Def = d, Dir = dir }; }
                res.Add(g != null ? Inspect(g) : new GameInfo { Def = d, State = LoaderState.Missing });
            }
            return res;
        }

        public static string RuntimeCore(string version = "2.8.3")
        {
            foreach (var key in new[] { @"Software\NVIDIA Corporation\PhysX\Runtimes", @"Software\Ageia Technologies" })
                try
                {
                    using (var b = RegistryKey.OpenBaseKey(RegistryHive.LocalMachine, RegistryView.Registry32)) using (var k = b.OpenSubKey(key))
                    {
                        var v = k != null ? k.GetValue("PhysXCore Path") as string : null;
                        if (v == null) continue;
                        string p = Path.Combine(v, "v" + version, "PhysXCore.dll");
                        if (File.Exists(p)) return p;
                    }
                }
                catch (Exception) { }
            return null;
        }

        public static bool HasNvidiaGpu()
        {
            try
            {
                using (var k = Registry.LocalMachine.OpenSubKey(@"SYSTEM\CurrentControlSet\Control\Class\{4d36e968-e325-11ce-bfc1-08002be10318}"))
                    if (k != null) foreach (var n in k.GetSubKeyNames())
                        try { using (var s = k.OpenSubKey(n)) { var d = s != null ? s.GetValue("DriverDesc") as string : null; if (d != null && d.IndexOf("NVIDIA", StringComparison.OrdinalIgnoreCase) >= 0) return true; } }
                        catch (Exception) { }
            }
            catch (Exception) { }
            return false;
        }

        // ---------------------------------------------------------------- state of one game
        public static GameInfo Inspect(GameInfo g)
        {
            if (g.Dir == null) { g.State = LoaderState.Missing; g.SetupIncomplete = false; return g; }
            try
            {
                byte[] cur = File.ReadAllBytes(g.LoaderPath), ours = OurLoader();
                g.State = !IsOurs(cur) ? LoaderState.Original : (ours != null && !Same(cur, ours)) ? LoaderState.Outdated : LoaderState.Current;
            }
            catch (Exception) { g.State = LoaderState.Original; }
            g.SetupIncomplete = g.State != LoaderState.Original && g.Def.AppId == 17410 && !MirrorSetupComplete(g.Dir);
            if (g.SetupIncomplete) g.State = LoaderState.Outdated;
            if (g.State == LoaderState.Current && g.Def.AppId == 49520 && Bl2BridgeInstalled(g.Dir))
                g.State = LoaderState.Outdated;     // the old SDK add-on is still there: Update removes it
            if (g.State == LoaderState.Current && (WantsPin(g) ? !PinnedCurrent(g) : Directory.Exists(Path.Combine(g.Dir, PinnedDir))))
                g.State = LoaderState.Outdated;     // a pin is missing, old, or no longer wanted (the loader would still prefer it to a now fully supported runtime)
            g.HasBackup = Backup(g) != null || AddedLoader(g);
            // A process with no threads has exited and is only held open by another (Metro 2033 after Steam relaunched it): not running.
            try { var ps = Process.GetProcessesByName(Path.GetFileNameWithoutExtension(g.Def.Exe)); g.Running = false; foreach (var p in ps) { try { if (p.Threads.Count > 0) g.Running = true; } catch (Exception) { g.Running = true; } p.Dispose(); } } catch (Exception) { g.Running = false; }
            CheckCore(g);
            g.Partial = g.CoreOk && (g.CoreText.Contains("single-threaded") || g.CoreText.Contains("partly supported"));
            g.Effects = PhysXEffects(g.Def);
            ReadWorking(g);
            return g;
        }

        static bool MirrorSetupComplete(string dir)
        {
            return File.Exists(Path.Combine(dir, "par_me_install.json"))
                && File.Exists(Path.Combine(dir, "par_allow280.txt"))
                && File.Exists(Path.Combine(dir, "par_me_effects.txt"))
                && File.Exists(Path.Combine(dir, "par_me_private_glass.txt"))
                && File.Exists(Path.Combine(dir, @"..\TdGame\CookedPC\Effects\PXPar_ImpactEffects.upk"));
        }

        // unhobblex_working.txt (loader/par_ctl.c): "<pid> <date> <time> game <id>", written at the first step that ran on several threads. The loader log of the
        // last start begins with "physx_loader attach, pid <pid>": a log from another process that installed a hook means the last start saw no such step.
        static void ReadWorking(GameInfo g)
        {
            g.Working = null; g.LastRunNoWork = false;
            string wpid = null;
            try
            {
                string w = Path.Combine(g.Dir, "unhobblex_working.txt");
                if (File.Exists(w)) { var parts = File.ReadAllText(w).Trim().Split(' '); wpid = parts[0]; g.Working = parts.Length > 1 ? parts[1] : File.GetLastWriteTime(w).ToString("yyyy-MM-dd"); }
                string log = Path.Combine(g.Dir, "physx_loader.log");
                if (g.Running || !File.Exists(log) || g.State == LoaderState.Original) return;
                var head = new char[65536]; int n;
                using (var r = new StreamReader(new FileStream(log, FileMode.Open, FileAccess.Read, FileShare.ReadWrite))) n = r.ReadBlock(head, 0, head.Length);
                string text = new string(head, 0, n);
                var m = Regex.Match(text, @"physx_loader attach, pid (\d+)");
                // A marker from a later run must not be contradicted by an older log.
                // A logged parallel-stage count is also direct evidence of work.
                bool newerLog = !File.Exists(w) || File.GetLastWriteTimeUtc(log) > File.GetLastWriteTimeUtc(w);
                bool loggedWork = Regex.IsMatch(text, @"collision stage calls parallel [1-9]\d*");
                g.LastRunNoWork = newerLog && !loggedWork && m.Success && m.Groups[1].Value != wpid && text.Contains("hook installed") && text.Contains("reports work in unhobblex_working.txt");
            }
            catch (Exception) { }
        }

        // ---------------------------------------------------------------- PhysX on the graphics card
        // The NVIDIA driver keeps the PhysX processor choice of its control panel under nvlddmkm: physxGpuId is all zero while it is "CPU",
        // NvCplPhysxAuto is 1 for "Auto-select" (which picks the graphics card). Read only; null when there is no NVIDIA driver.
        public static bool? PhysXOnGpu()
        {
            try
            {
                bool seen = false;
                using (var k = Registry.LocalMachine.OpenSubKey(@"SYSTEM\CurrentControlSet\Services\nvlddmkm\Parameters\NVAPI"))
                {
                    var v = k != null ? k.GetValue("physxGpuId") as byte[] : null;
                    if (v != null) { seen = true; foreach (var b in v) if (b != 0) return true; }
                }
                using (var k = Registry.LocalMachine.OpenSubKey(@"SYSTEM\CurrentControlSet\Services\nvlddmkm\Parameters\Global\NVTweak"))
                {
                    var a = k != null ? k.GetValue("NvCplPhysxAuto") : null;
                    if (a is int) { seen = true; if ((int)a != 0) return true; }
                }
                return seen ? (bool?)false : null;
            }
            catch (Exception) { return null; }
        }

        // The graphics card the NVIDIA PhysX setting names: physxGpuId's second byte is its PCI bus, matched against the display adapters' LocationInformation
        // ("...;(bus,device,function)").  Null for CPU, Auto-select, or no match.  RTX 50-series cards (no 32-bit CUDA) cannot run these games' GPU PhysX.
        public static string PhysXGpuName()
        {
            try
            {
                byte[] id;
                using (var k = Registry.LocalMachine.OpenSubKey(@"SYSTEM\CurrentControlSet\Services\nvlddmkm\Parameters\NVAPI")) id = k != null ? k.GetValue("physxGpuId") as byte[] : null;
                if (id == null || id.Length < 2 || id[1] == 0) return null;
                string bus = "(" + id[1].ToString() + ",";
                using (var pci = Registry.LocalMachine.OpenSubKey(@"SYSTEM\CurrentControlSet\Enum\PCI"))
                    if (pci != null) foreach (var dev in pci.GetSubKeyNames())
                    {
                        if (!dev.StartsWith("VEN_10DE", StringComparison.OrdinalIgnoreCase)) continue;
                        using (var d = pci.OpenSubKey(dev)) if (d != null) foreach (var inst in d.GetSubKeyNames())
                            using (var i = d.OpenSubKey(inst))
                            {
                                var loc = i != null ? i.GetValue("LocationInformation") as string : null;
                                var cls = i != null ? i.GetValue("ClassGUID") as string : null;
                                if (loc == null || !loc.Contains(bus) || !string.Equals(cls, "{4d36e968-e325-11ce-bfc1-08002be10318}", StringComparison.OrdinalIgnoreCase)) continue;
                                var desc = (i.GetValue("FriendlyName") ?? i.GetValue("DeviceDesc")) as string;
                                if (desc != null) return desc.Substring(desc.LastIndexOf(';') + 1);
                            }
                    }
            }
            catch (Exception) { }
            return null;
        }
        public static bool LacksGpuPhysX(string gpuName) { return gpuName != null && Regex.IsMatch(gpuName, @"RTX\s*50[0-9]0"); }

        public static void OpenNvidiaControlPanel()
        {
            foreach (var exe in new[] { @"C:\Program Files\NVIDIA Corporation\Control Panel Client\nvcplui.exe", @"C:\Windows\System32\nvcplui.exe" })
                if (File.Exists(exe)) { Process.Start(exe); return; }
            Process.Start(Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.Windows), "explorer.exe"), @"shell:AppsFolder\NVIDIACorp.NVIDIAControlPanel_56jybvy8sckqj!NVIDIACorp.NVIDIAControlPanel");   // the Microsoft Store version
        }

        // ---------------------------------------------------------------- the game's own PhysX effects setting
        // Text configs only: Borderlands 2 and Arkham Asylum (UE3 ini, PhysXLevel 0 = off), both Metros (user.cfg, ph_advanced_physX). The games write them on
        // exit, so they are changed only while the game is closed; the first change keeps a copy as <file>.unhobblex.bak. Mafia II keeps its settings in a
        // binary file: only the hint there.
        static List<string> SettingFiles(GameDef d)
        {
            var l = new List<string>();
            string docs = Environment.GetFolderPath(Environment.SpecialFolder.MyDocuments), local = Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData);
            try
            {
                if (d.Exe == "Borderlands2.exe") l.Add(Path.Combine(docs, @"My Games\Borderlands 2\WillowGame\Config\WillowEngine.ini"));
                else if (d.Exe == "ShippingPC-BmGame.exe") l.Add(Path.Combine(docs, @"Square Enix\Batman Arkham Asylum GOTY\BmGame\Config\BmEngine.ini"));
                else if (d.Exe == "BatmanAC.exe")       // the launcher's choice (UserEngine.ini, UTF-16) is applied over BmEngine.ini when the game starts: both must say on
                    foreach (var n in new[] { "UserEngine.ini", "BmEngine.ini" }) l.Add(Path.Combine(docs, @"WB Games\Batman Arkham City GOTY\BmGame\Config\" + n));
                else if (d.Exe == "metro2033.exe") l.Add(Path.Combine(local, @"4A Games\Metro 2033\user.cfg"));
                else if (d.Exe == "MetroLL.exe") { string root = Path.Combine(local, @"4A Games\Metro LL"); if (Directory.Exists(root)) foreach (var sub in Directory.GetDirectories(root)) l.Add(Path.Combine(sub, "user.cfg")); }
            }
            catch (Exception) { }
            return l.FindAll(File.Exists);
        }

        static string IniSection(GameDef d) { return d.Exe == "Borderlands2.exe" ? "SystemSettings" : "Engine.Engine"; }

        public static int PhysXEffects(GameDef d)
        {
            int result = -1;
            foreach (var f in SettingFiles(d))
                try
                {
                    Encoding enc; string text = ReadText(f, out enc);
                    int v = f.EndsWith(".cfg", StringComparison.OrdinalIgnoreCase) ? CfgValue(text, "ph_advanced_physX") : IniValue(text, IniSection(d), "PhysXLevel");
                    if (v == 0 || (v < 0 && f.EndsWith(".cfg", StringComparison.OrdinalIgnoreCase))) return 0;    // a Metro config without the line: the game's default, off
                    if (v > 0) result = 1;
                }
                catch (Exception) { }
            return result;
        }

        public static void TurnOnPhysXEffects(GameDef d)
        {
            EnsureClosed(d);
            foreach (var f in SettingFiles(d))
            {
                Encoding enc; string text = ReadText(f, out enc);
                bool cfg = f.EndsWith(".cfg", StringComparison.OrdinalIgnoreCase);
                string next = cfg ? CfgSet(text, "ph_advanced_physX", "1") : IniValue(text, IniSection(d), "PhysXLevel") > 0 ? text : IniSet(text, IniSection(d), "PhysXLevel", "2");
                if (next == text) continue;
                string bak = f + ".unhobblex.bak"; if (!File.Exists(bak)) File.Copy(f, bak);
                WriteText(f, next, enc);
            }
        }

        public static void EnsureClosed(GameDef d)
        {
            var processes = Process.GetProcessesByName(Path.GetFileNameWithoutExtension(d.Exe));
            bool running = false;                   // a thread-less process has exited, but Windows can retain its mapped DLLs
            foreach (var process in processes) { try { if (process.Threads.Count > 0) running = true; } catch (Exception) { running = true; } process.Dispose(); }
            if (running) throw new InvalidOperationException(d.Name + " is running. Close the game first.");
        }

        static string ReadText(string path, out Encoding enc)
        {
            var b = File.ReadAllBytes(path);
            if (b.Length >= 3 && b[0] == 0xEF && b[1] == 0xBB && b[2] == 0xBF) { enc = new UTF8Encoding(true); return Encoding.UTF8.GetString(b, 3, b.Length - 3); }
            if (b.Length >= 2 && b[0] == 0xFF && b[1] == 0xFE) { enc = new UnicodeEncoding(false, true); return Encoding.Unicode.GetString(b, 2, b.Length - 2); }
            if (b.Length >= 2 && b[0] == 0xFE && b[1] == 0xFF) { enc = new UnicodeEncoding(true, true); return Encoding.BigEndianUnicode.GetString(b, 2, b.Length - 2); }
            enc = Encoding.Default; return enc.GetString(b);
        }
        static void WriteText(string path, string text, Encoding enc)
        {
            var pre = enc.GetPreamble(); var body = enc.GetBytes(text);
            using (var f = new FileStream(path, FileMode.Create, FileAccess.Write)) { f.Write(pre, 0, pre.Length); f.Write(body, 0, body.Length); }
        }
        static Match IniKey(string text, string section, string key, out int bodyStart)
        {
            bodyStart = -1;
            var h = Regex.Match(text, @"(?im)^\[" + Regex.Escape(section) + @"\][ \t]*\r?$");
            if (!h.Success) return Match.Empty;
            bodyStart = h.Index + h.Length;
            var next = Regex.Match(text.Substring(bodyStart), @"(?m)^\[");
            string body = next.Success ? text.Substring(bodyStart, next.Index) : text.Substring(bodyStart);
            var m = Regex.Match(body, @"(?im)^" + Regex.Escape(key) + @"[ \t]*=[ \t]*(\d+)");
            return m;
        }
        static int IniValue(string text, string section, string key)
        {
            int start; var m = IniKey(text, section, key, out start);
            int v; return m.Success && int.TryParse(m.Groups[1].Value, out v) ? v : -1;
        }
        static string IniSet(string text, string section, string key, string value)
        {
            int start; var m = IniKey(text, section, key, out start);
            if (start < 0) return text;
            if (m.Success) { int at = start + m.Groups[1].Index; return text.Substring(0, at) + value + text.Substring(at + m.Groups[1].Length); }
            string nl = text.Contains("\r\n") ? "\r\n" : "\n";
            return text.Substring(0, start) + nl + key + "=" + value + text.Substring(start);
        }
        static int CfgValue(string text, string key)
        {
            var m = Regex.Match(text, @"(?m)^" + Regex.Escape(key) + @"[ \t]+(\d+)");
            int v; return m.Success && int.TryParse(m.Groups[1].Value, out v) ? v : -1;
        }
        static string CfgSet(string text, string key, string value)
        {
            var m = Regex.Match(text, @"(?m)^" + Regex.Escape(key) + @"[ \t]+(\d+)");
            if (m.Success) return m.Groups[1].Value == value ? text : text.Substring(0, m.Groups[1].Index) + value + text.Substring(m.Groups[1].Index + m.Groups[1].Length);
            string nl = text.Contains("\r\n") ? "\r\n" : "\n";
            return text + (text.Length > 0 && !text.EndsWith("\n") ? nl : "") + key + " " + value + nl;
        }

        // " Found: PhysXCore 2.7.3.28, 4,146,456 bytes." - so a report of an unknown build says which one it is
        static string Found(string core)
        {
            try
            {
                var v = FileVersionInfo.GetVersionInfo(core);
                return string.Format(System.Globalization.CultureInfo.InvariantCulture, " Found: PhysXCore {0}.{1}.{2}.{3}, {4:N0} bytes.", v.FileMajorPart, v.FileMinorPart, v.FileBuildPart, v.FilePrivatePart, new FileInfo(core).Length);
            }
            catch (Exception) { return ""; }
        }

        static void CheckCore(GameInfo g)
        {
            g.CoreOk = false; g.RuntimeMissing = false;
            try
            {
                string local = Path.Combine(g.Dir, "PhysXCore.dll");
                if (g.Def.LocalCore)
                {
                    if (!File.Exists(local)) { g.CoreText = "PhysXCore.dll is missing from the game folder."; return; }
                    if (g.Def.Exe == "MetroLL.exe")
                    {
                        if (new FileInfo(local).Length != CoreLastLight || Crc32(local) != CoreLastLightCrc)
                            g.CoreText = "This Last Light PhysX build is not supported (original game, not Redux)." + Found(local);
                        else if (!File.Exists(Path.Combine(g.Dir, "cudart32_41_22.dll")))
                            g.CoreText = "Last Light's bundled cudart32_41_22.dll is missing. Restore the game files first.";
                        else { g.CoreOk = true; g.CoreText = "Verified PhysX build: particle collision and cloth threading. UnhobbleX collision caching and UnhobbleX+ settled-particle sleep are available."; }
                        return;
                    }
                    if (g.Def.Exe == "BatmanAC.exe")
                    {
                        if (new FileInfo(local).Length == CoreArkhamCity && Crc32(local) == CoreArkhamCityCrc) { g.CoreOk = true; g.CoreText = "Verified PhysX build: particle collision threaded."; }
                        else g.CoreText = "This Arkham City PhysX build is not one UnhobbleX knows: it will change nothing." + Found(local);
                        return;
                    }
                    if (new FileInfo(local).Length == CoreBl2 && Crc32(local) == CoreBl2Crc) { g.CoreOk = true; g.CoreText = "PhysX build supported."; }
                    else g.CoreText = "This version of the game has a PhysX build UnhobbleX does not know: it will change nothing." + Found(local);
                    return;
                }
                if (g.Def.RuntimeVersion == "2.8.0")       // separately verified experimental collision hook
                {
                    string rt = RuntimeCore("2.8.0");
                    const string known = "Experimental support: UnhobbleX and UnhobbleX+ thread glass, debris and particle collisions. UnhobbleX Max adds extra action effects and no-clip flight.";
                    if (File.Exists(local))
                    {
                        if (new FileInfo(local).Length == CoreMirrorsBundled && Crc32(local) == CoreMirrorsBundledCrc) { g.CoreOk = true; g.CoreText = known; }
                        else g.CoreText = "Experimental. The PhysXCore.dll in the game folder is a build UnhobbleX does not know: no speed-up." + Found(local);
                    }
                    else if (rt == null) { g.RuntimeMissing = true; g.CoreText = "NVIDIA PhysX System Software (with the 2.8.0 runtime) is not installed; the game needs it."; }
                    else if (new FileInfo(rt).Length == CoreMirrors && Crc32(rt) == CoreMirrorsCrc) { g.CoreOk = true; g.CoreText = known; }
                    else g.CoreText = "Experimental. This PhysX 2.8.0 runtime is a build UnhobbleX does not know: no speed-up." + Found(rt);
                    return;
                }
                string pinned = PinnedCore(g);
                string core = File.Exists(local) ? local : File.Exists(pinned) ? pinned : RuntimeCore(g.Def.RuntimeVersion);
                if (core != pinned && WantsPin(g))
                { g.CoreOk = true; g.CoreText = "Install sets the game up with the PhysX " + Bundle(g).Core + " that came with it: " + Bundle(g).Support + "."; return; }
                if (core == null) { g.RuntimeMissing = true; g.CoreText = "NVIDIA PhysX System Software is not installed (the game needs it, on any graphics card)."; return; }
                long len = new FileInfo(core).Length;
                if (g.Def.RuntimeVersion == "2.7.3")
                {
                    uint crc = File.Exists(local) ? 0 : Crc32(core);
                    if (File.Exists(local)) g.CoreText = "The game folder has its own PhysXCore.dll, a build UnhobbleX does not know: no speed-up." + Found(local);
                    else if ((len == CoreCryo && crc == CoreCryoCrc) || (len == CoreCryo28 && crc == CoreCryo28Crc) || (len == CoreCryo57 && crc == CoreCryo57Crc))
                    {
                        g.CoreOk = true;
                        g.CoreText = "PhysX " + (len == CoreCryo ? "2.7.3.50" : len == CoreCryo28 ? "2.7.3.28 (the one the demo installs)" : "2.7.3.57 (current NVIDIA PhysX 9.23)")
                                   + " supported: particle collision, neighbour search and SPH passes threaded, exact helper speed-ups. Simulator checks passed; about 4.7x the frame rate in the demo (measured on 2.7.3.50).";
                    }
                    else g.CoreText = "This PhysX 2.7.3 runtime is a build UnhobbleX does not know: no speed-up." + Found(core) + " Supported: 2.7.3.50 (PhysX System Software 9.10.0513), 2.7.3.28 (the PhysX 8.11.18 that comes with the demo) and 2.7.3.57 (PhysX 9.23).";
                    return;
                }
                if (g.Def.RuntimeVersion == "2.8.1")
                {
                    uint crc = Crc32(core);
                    if (len == CoreArkham && crc == CoreArkhamCrc)
                    { g.CoreOk = true; g.CoreText = "PhysX 2.8.1.51 supported: particle collision and cloth threading, with in-game cloth gains measured. UnhobbleX+ offers an experimental adaptive cloth budget."; }
                    else if (len == CoreArkham33 && crc == CoreArkham33Crc)
                    { g.CoreOk = true; g.CoreText = "PhysX 2.8.1.33 (the one that comes with the game) supported: particle collision and cloth threading. UnhobbleX+ offers an experimental adaptive cloth budget."; }
                    else if (len == CoreArkham58 && crc == CoreArkham58Crc)
                    { g.CoreOk = true; g.CoreText = "PhysX 2.8.1.58 (current NVIDIA PhysX 9.23) partly supported: particle collision threaded. Cloth stays single-threaded and the UnhobbleX+ cloth preview is not available on this build."; }
                    else g.CoreText = "This PhysX 2.8.1 core is a build UnhobbleX does not know: no speed-up." + Found(core) + " Supported: 2.8.1.51 (PhysX System Software 9.10.0513), 2.8.1.33 (the PhysX 9.09.0814 that comes with the game) and 2.8.1.58 (PhysX 9.23, collision only).";
                    return;
                }
                if (len == Core283Old) { g.CoreOk = true; g.CoreText = g.Def.Cloth ? "PhysX build supported: particles and cloth." : "PhysX build supported."; }
                else if (len == Core283New) { g.CoreOk = true; g.CoreText = g.Def.Cloth ? "PhysX build supported: particles (cloth stays single-threaded on this build)." : "PhysX build supported."; }
                else if (len == Core283Metro && Crc32(core) == Core283MetroCrc) { g.CoreOk = true; g.CoreText = g.Def.Cloth ? "PhysX 2.8.3.31 supported: particles (cloth stays single-threaded on this build)." : "PhysX 2.8.3.31 (the one that comes with Metro 2033) supported. Simulator checks passed; in-game validation pending."; }
                else g.CoreText = "The installed PhysX 2.8.3 runtime is a build UnhobbleX does not know: it will change nothing." + Found(core);
            }
            catch (Exception ex) { g.CoreText = "Could not check the PhysX build: " + ex.Message; }
            finally { if (!g.Def.LocalCore && File.Exists(PinnedCore(g)) && !File.Exists(Path.Combine(g.Dir, "PhysXCore.dll"))) g.CoreText = "Runs on the PhysX that came with the game. " + g.CoreText; }
        }

        static string Backup(GameInfo g)
        {
            foreach (var n in new[] { "PhysXLoader.dll.orig", "PhysXLoader.dll.orig_bl2" }) { string p = Path.Combine(g.Dir, n); if (File.Exists(p)) return p; }
            return null;
        }

        static bool AddedLoader(GameInfo g)
        {
            return g.Def.SystemLoader && File.Exists(Path.Combine(g.Dir, AddedLoaderMarker));
        }

        // ---------------------------------------------------------------- the game's own PhysX
        static string PinnedCore(GameInfo g) { return Path.Combine(g.Dir, PinnedDir, "v" + g.Def.RuntimeVersion, "PhysXCore.dll"); }

        // the known installer that came with the game, if it is there
        static BundledPhysX Bundle(GameInfo g)
        {
            if (g.Def.Bundled == null || g.Dir == null) return null;
            try
            {
                var f = new FileInfo(Path.GetFullPath(Path.Combine(g.Dir, g.Def.Bundled)));
                if (f.Exists) foreach (var b in Bundles) if (b.Size == f.Length) return b;
            }
            catch (Exception) { }
            return null;
        }

        // unpack the game's own core whenever UnhobbleX supports it and the game does not carry a PhysXCore.dll of its own next to the loader (that one
        // would win): every player then runs the same core, whatever PhysX System Software is installed.  GPU PhysX is unaffected: with the NVIDIA setting
        // on GPU the loader takes NVIDIA's runtime build first (physx_loader.c, runtime_first), since the shipped 2009/2010 builds do nothing on current cards.
        static bool WantsPin(GameInfo g) { var b = Bundle(g); return b != null && b.Support != null && !File.Exists(Path.Combine(g.Dir, "PhysXCore.dll")); }

        static bool PinnedCurrent(GameInfo g)
        {
            var b = Bundle(g); string core = PinnedCore(g);
            try { return b != null && File.Exists(core) && new FileInfo(core).Length == b.CoreSize && Crc32(core) == b.CoreCrc && File.Exists(Path.Combine(Path.GetDirectoryName(core), "PhysXCooking.dll")); }
            catch (Exception) { return false; }
        }

        // Unpacks the core, its cooking library and its CUDA runtime DLL from the game's PhysX installer with an administrative install (msiexec /a only
        // copies the files out: nothing is installed or registered, no administrator rights needed).
        static void Pin(GameInfo g)
        {
            var b = Bundle(g); string src = Path.GetFullPath(Path.Combine(g.Dir, g.Def.Bundled));
            string tmp = Path.Combine(Path.GetTempPath(), "UnhobbleX_PhysX_" + Guid.NewGuid().ToString("N"));
            string dest = Path.GetDirectoryName(PinnedCore(g)), fresh = dest + ".new";
            Directory.CreateDirectory(tmp);
            try
            {
                string msi = src;
                if (b.MsiAt > 0)
                {
                    msi = Path.Combine(tmp, "physx.msi");
                    using (var i = new FileStream(src, FileMode.Open, FileAccess.Read, FileShare.Read)) using (var o = File.Create(msi))
                    {
                        i.Position = b.MsiAt; var buf = new byte[1 << 16]; long left = b.MsiLen;
                        while (left > 0) { int n = i.Read(buf, 0, (int)Math.Min(buf.Length, left)); if (n <= 0) throw new EndOfStreamException(); o.Write(buf, 0, n); left -= n; }
                    }
                }
                string x = Path.Combine(tmp, "x");
                var psi = new ProcessStartInfo(Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.System), "msiexec.exe"), "/a \"" + msi + "\" /qn TARGETDIR=\"" + x + "\"") { UseShellExecute = false, CreateNoWindow = true };
                using (var p = Process.Start(psi))
                {
                    if (!p.WaitForExit(180000)) { try { p.Kill(); } catch (Exception) { } throw new TimeoutException("Unpacking the installer took too long."); }
                    if (p.ExitCode == 1618) throw new InvalidOperationException("Another installation is running. Wait for it to finish and press Update.");
                    if (p.ExitCode != 0) throw new InvalidOperationException("Windows Installer could not unpack it (error " + p.ExitCode + ").");
                }
                string core = null;
                foreach (var c in Directory.GetFiles(x, "PhysXCore.dll", SearchOption.AllDirectories))
                    if (string.Equals(Path.GetFileName(Path.GetDirectoryName(c)), "v" + g.Def.RuntimeVersion, StringComparison.OrdinalIgnoreCase)) { core = c; break; }
                if (core == null || new FileInfo(core).Length != b.CoreSize || Crc32(core) != b.CoreCrc) throw new InvalidDataException("The installer does not hold the expected PhysX " + b.Core + " core.");
                if (Directory.Exists(fresh)) Directory.Delete(fresh, true);
                Directory.CreateDirectory(fresh);
                File.Copy(core, Path.Combine(fresh, "PhysXCore.dll"));
                File.Copy(Path.Combine(Path.GetDirectoryName(core), "PhysXCooking.dll"), Path.Combine(fresh, "PhysXCooking.dll"));
                foreach (var c in Directory.GetFiles(x, "*cudart*.dll", SearchOption.AllDirectories))      // cudart32_30_9.dll or physxcudart_20.dll, which the core imports
                {
                    string n = Path.GetFileName(c);
                    if (n.IndexOf("64", StringComparison.Ordinal) < 0 && !File.Exists(Path.Combine(fresh, n))) File.Copy(c, Path.Combine(fresh, n));
                }
                if (Directory.Exists(dest)) Directory.Delete(dest, true);
                Directory.Move(fresh, dest);
            }
            catch (UnauthorizedAccessException) { throw; }
            catch (Exception ex) { throw new InvalidOperationException("UnhobbleX is installed, but the PhysX " + b.Core + " that came with " + g.Def.Name + " could not be unpacked: " + ex.Message, ex); }
            finally { try { Directory.Delete(tmp, true); } catch (Exception) { } try { if (Directory.Exists(fresh)) Directory.Delete(fresh, true); } catch (Exception) { } }
        }

        // ---------------------------------------------------------------- install / remove (throw on failure)
        static void WriteLoader(string path, byte[] bytes)
        {
            if (File.Exists(path) && Same(File.ReadAllBytes(path), bytes)) return;
            string token = Guid.NewGuid().ToString("N");
            string staged = path + ".unhobblex-new-" + token, retired = path + ".unhobblex-retired-" + token;
            bool moved = false;
            try {
                File.WriteAllBytes(staged, bytes);
                if (!Same(File.ReadAllBytes(staged), bytes)) throw new IOException("Staged loader verification failed.");
                // An exited process can retain an image mapping that prevents
                // overwriting the DLL but permits renaming it. Keep that image
                // intact and put the complete new file at the original path.
                if (File.Exists(path)) { File.Move(path, retired); moved = true; }
                try { File.Move(staged, path); }
                catch {
                    if (moved) {
                        try { File.Move(retired, path); moved = false; }
                        catch (Exception restore) { throw new IOException("Loader replacement could not finish. The previous loader is preserved at " + retired + ". Restore it to " + path + ".", restore); }
                    }
                    throw;
                }
            } catch (IOException ex) {
                throw new IOException("Could not replace " + path + ". A leftover process can lock a DLL even after the game has closed. If retrying fails, restart Windows. " + ex.Message, ex);
            } finally {
                try { if (File.Exists(staged)) File.Delete(staged); } catch (IOException) {} catch (UnauthorizedAccessException) {}
            }
            // Discard the retired copy if Windows permits; otherwise leave it
            // intact. This never replaces the permanent original-game .orig backup.
            if (moved) { try { File.Delete(retired); } catch (IOException) {} catch (UnauthorizedAccessException) {} }
        }
        public static void Install(GameInfo g)
        {
            byte[] ours = OurLoader();
            if (ours == null) throw new InvalidOperationException("This build of the panel does not contain the loader. Put PhysXLoader.dll (from the UnhobbleX download) next to this program.");
            Inspect(g);
            if (g.Running) throw new InvalidOperationException(g.Def.Name + " is running. Close the game first.");
            if (!File.Exists(g.LoaderPath))
            {
                if (!g.Def.SystemLoader) throw new FileNotFoundException("The game's PhysXLoader.dll is missing.", g.LoaderPath);
                if (Backup(g) == null) File.WriteAllText(Path.Combine(g.Dir, AddedLoaderMarker), "Original installation used the system loader; Remove deletes only UnhobbleX's local loader.\r\n");
            }
            else if (g.State == LoaderState.Original && Backup(g) == null)
                File.Copy(g.LoaderPath, Path.Combine(g.Dir, "PhysXLoader.dll.orig")); // never overwrites an existing backup
            WriteLoader(g.LoaderPath, ours);
            string par = Path.Combine(g.Dir, "physx_par.txt");
            if (!File.Exists(par)) File.WriteAllText(par, DefaultThreads(g.Def).ToString());   // keep the user's own startup default
            if (WantsPin(g)) { if (!PinnedCurrent(g)) Pin(g); }
            else { string pin = Path.Combine(g.Dir, PinnedDir); if (Directory.Exists(pin)) Directory.Delete(pin, true); }   // e.g. a fully supported runtime was installed since
            Inspect(g);
        }

        public static void Remove(GameInfo g)
        {
            Inspect(g);
            if (g.Running) throw new InvalidOperationException(g.Def.Name + " is running. Close the game first.");
            if (g.State == LoaderState.Original) return;
            string from = Backup(g);
            if (from != null) File.Copy(from, g.LoaderPath, true);
            else if (AddedLoader(g)) File.Delete(g.LoaderPath); // Inspect confirmed this is our loader
            else throw new NoBackupException("There is no backup of the game's original PhysXLoader.dll in this folder.");
            if (AddedLoader(g)) File.Delete(Path.Combine(g.Dir, AddedLoaderMarker));
            foreach (var n in new[] { "physx_par.txt", "physx_processor.txt", "physx_loader.log", "unhobblex_working.txt" }) { string p = Path.Combine(g.Dir, n); if (File.Exists(p)) File.Delete(p); }
            string pin = Path.Combine(g.Dir, PinnedDir); if (Directory.Exists(pin)) Directory.Delete(pin, true);   // only our own loader looks there
            Inspect(g);
        }
    }

    // Discovery is disk/process work. Share a short-lived snapshot between the
    // two pages, on workers only; never let tab activation wait for this lock.
    static class GameDiscovery
    {
        internal sealed class Snapshot { public List<GameInfo> Games; public bool HasNvidia; public bool? PhysXOnGpu; }
        static readonly object gate=new object();
        static Snapshot cached; static long stamp; static int generation,cachedGeneration;
        public static void Start(BackgroundWorker worker,object request)
        {
            // Application.Run normally supplies this context. Explicitly keep
            // completion on the UI thread for embedded and pre-show callers too.
            var previous=System.Threading.SynchronizationContext.Current;
            if(previous is WindowsFormsSynchronizationContext) {worker.RunWorkerAsync(request);return;}
            System.Threading.SynchronizationContext.SetSynchronizationContext(new WindowsFormsSynchronizationContext());
            try {worker.RunWorkerAsync(request);}
            finally {System.Threading.SynchronizationContext.SetSynchronizationContext(previous);}
        }
        public static void Invalidate() {System.Threading.Interlocked.Increment(ref generation);}
        static GameInfo Copy(GameInfo g) {return new GameInfo {Def=g.Def,Dir=g.Dir,Steam=g.Steam,State=g.State,HasBackup=g.HasBackup,Running=g.Running,CoreOk=g.CoreOk,RuntimeMissing=g.RuntimeMissing,CoreText=g.CoreText,Partial=g.Partial,Effects=g.Effects,Working=g.Working,LastRunNoWork=g.LastRunNoWork};}
        public static Snapshot Read(bool force)
        {
            lock(gate) {
                int version=System.Threading.Interlocked.CompareExchange(ref generation,0,0);
                long now=Stopwatch.GetTimestamp();
                if(force || cached==null || cachedGeneration!=version || now-stamp>5*Stopwatch.Frequency) {
                    cached=new Snapshot {Games=Installer.FindGames(),HasNvidia=Installer.HasNvidiaGpu(),PhysXOnGpu=Installer.PhysXOnGpu()};
                    cachedGeneration=version;stamp=Stopwatch.GetTimestamp();
                }
                var games=new List<GameInfo>();foreach(var game in cached.Games)games.Add(Copy(game));
                return new Snapshot {Games=games,HasNvidia=cached.HasNvidia,PhysXOnGpu=cached.PhysXOnGpu};
            }
        }
        public static bool Same(List<GameInfo> a,List<GameInfo> b)
        {
            if(a.Count!=b.Count)return false;
            for(int i=0;i<a.Count;++i) {
                var x=a[i];var y=b[i];
                if(x.Def!=y.Def || x.Dir!=y.Dir || x.Steam!=y.Steam || x.State!=y.State || x.HasBackup!=y.HasBackup || x.Running!=y.Running || x.CoreOk!=y.CoreOk || x.RuntimeMissing!=y.RuntimeMissing || x.CoreText!=y.CoreText || x.Effects!=y.Effects || x.Working!=y.Working || x.LastRunNoWork!=y.LastRunNoWork)return false;
            }
            return true;
        }
    }

    // ------------------------------------------------------------------------------------------------ embedded page
    // "Your games": one row per game UnhobbleX is set up in (status in plain words, Play, a ••• menu), a banner for supported games found but not set up yet,
    // one button that sets up / updates everything at once, and a banner for checking the NVIDIA CPU/GPU selection.
    class GamesView : UserControl
    {
        sealed class BufferedPanel : Panel
        {
            public BufferedPanel() { DoubleBuffered = true; ResizeRedraw = true; }
        }
        readonly Panel content = new BufferedPanel();
        readonly ReadableToolTip tips = new ReadableToolTip { AutoPopDelay = 15000, InitialDelay = 450, ReshowDelay = 100, ShowAlways = true };
        ToolStripDropDown statusPopup;
        ToolStripDropDown statusHelpPopup;
        readonly Timer statusPopupTimer = new Timer { Interval = 10000 };
        List<GameInfo> games = new List<GameInfo>(); readonly List<GameInfo> extra = new List<GameInfo>();
        readonly Font titleFont = new Font("Segoe UI", 20f, FontStyle.Bold), subFont = new Font("Segoe UI", 11f), nameFont = new Font("Segoe UI", 11.5f, FontStyle.Bold),
                      statusFont = new Font("Segoe UI", 10.5f), buttonFont = new Font("Segoe UI", 10f, FontStyle.Bold), smallFont = new Font("Segoe UI", 9f);
        bool building, hasNvidia, scanAgain, scanned; volatile bool closing; bool? onGpu;
        string message = ""; Color messageColor;
        readonly ResizeLayoutScheduler resizeLayout;
        readonly BackgroundWorker discovery = new BackgroundWorker();
        readonly BackgroundWorker iconWorker = new BackgroundWorker();
        sealed class IconRequest { public string Path; public int Pixels; }
        readonly List<IconRequest> pendingIcons = new List<IconRequest>();
        internal static Func<string,int,Bitmap> IconLoaderOverride = null;
        readonly BackgroundWorker operation = new BackgroundWorker { WorkerReportsProgress = true };
        bool operationBusy;
        OperationRequest activeOperation;
        public bool IsBusy { get { return operationBusy; } }
        public event EventHandler OperationStateChanged;
        sealed class OperationRequest
        {
            public GameInfo Game;
            public Action<BackgroundWorker, OperationRequest> Run;
            public string Message;
            public Color Color;
        }
        sealed class ScanRequest { public bool Force; public GameInfo[] Extra; }
        readonly Dictionary<string, Bitmap> icons = new Dictionary<string, Bitmap>(StringComparer.OrdinalIgnoreCase);
        float s = 1f;
        static readonly Color Good = Color.FromArgb(30, 132, 73), Warn = Color.FromArgb(176, 96, 0), Bad = Color.FromArgb(190, 40, 40), Info = Color.FromArgb(40, 100, 180),
                              Dim = Color.FromArgb(105, 112, 124), Line = Color.FromArgb(226, 230, 236), Ink = Color.FromArgb(28, 34, 44);

        public GamesView()
        {
            Text = "UnhobbleX · Games"; Font = smallFont; AutoScaleMode = AutoScaleMode.None;
            BackColor = Color.White; ForeColor = Ink; AutoScroll = true; DoubleBuffered = true;
            using (var g = CreateGraphics()) s = g.DpiX / 96f;
            Controls.Add(content);
            statusPopupTimer.Tick += delegate { HideStatusHelp(); };
            VisibleChanged += delegate { if (!Visible) HideStatusHelp(); };
            operation.DoWork += delegate(object sender, DoWorkEventArgs e) {
                var request = (OperationRequest)e.Argument;
                request.Run(operation, request); e.Result = request;
            };
            operation.ProgressChanged += delegate(object sender, ProgressChangedEventArgs e) {
                if (!closing) Say((string)e.UserState, Dim);
            };
            operation.RunWorkerCompleted += delegate(object sender, RunWorkerCompletedEventArgs e) {
                if (closing || IsDisposed) return;
                var request = activeOperation; activeOperation = null;
                SetOperationBusy(false);
                if (e.Error != null) OperationError(e.Error, request.Game);
                else {
                    Say(request.Message, request.Color);
                }
                GameDiscovery.Invalidate(); Reload(true);
            };
            discovery.DoWork += delegate(object sender, DoWorkEventArgs e) {
                var request = (ScanRequest)e.Argument;
                var snapshot = GameDiscovery.Read(request.Force);
                foreach (var added in request.Extra) for (int i = 0; i < snapshot.Games.Count; ++i)
                    if (snapshot.Games[i].Def == added.Def && snapshot.Games[i].Dir == null)
                        snapshot.Games[i] = Installer.Inspect(new GameInfo { Def = added.Def, Dir = added.Dir, Steam = added.Steam });
                e.Result = snapshot;
            };
            discovery.RunWorkerCompleted += delegate(object sender, RunWorkerCompletedEventArgs e) {
                if (closing || IsDisposed || Disposing) return;
                if (e.Error != null) Say("Could not check your games: " + e.Error.Message, Bad);
                else {
                    var snapshot = (GameDiscovery.Snapshot)e.Result;
                    games = snapshot.Games; hasNvidia = snapshot.HasNvidia; onGpu = snapshot.PhysXOnGpu; scanned = true;
                    Build();
                }
                if (scanAgain) { scanAgain = false; Reload(true); }
            };
            iconWorker.DoWork += delegate(object sender,DoWorkEventArgs e) {
                var result=new Dictionary<string,Bitmap>(StringComparer.OrdinalIgnoreCase);
                try {
                    foreach(var request in (IconRequest[])e.Argument) {
                        if(closing)break;
                        Bitmap bitmap=null;
                        try {bitmap=IconLoaderOverride!=null?IconLoaderOverride(request.Path,request.Pixels):LoadGameIcon(request.Path,request.Pixels);}catch{}
                        if(bitmap!=null)result[request.Path]=bitmap;
                    }
                } finally {if(closing){foreach(var bitmap in result.Values)bitmap.Dispose();result.Clear();}}
                e.Result=result;
            };
            iconWorker.RunWorkerCompleted += delegate(object sender,RunWorkerCompletedEventArgs e) {
                if(e.Error==null && !e.Cancelled) {
                    var loaded=(Dictionary<string,Bitmap>)e.Result;
                    if(closing || IsDisposed || Disposing){foreach(var bitmap in loaded.Values)bitmap.Dispose();return;}
                    foreach(var item in loaded) {
                        Bitmap old;icons.TryGetValue(item.Key,out old);icons[item.Key]=item.Value;
                        foreach(var row in rowViews)if(string.Equals(row.IconKey,item.Key,StringComparison.OrdinalIgnoreCase))row.Icon.Image=item.Value;
                        if(old!=null)old.Dispose();
                    }
                }
                StartIcons();
            };
            resizeLayout = new ResizeLayoutScheduler(this, Build);
            Resize += delegate {
                if (building) return;
                resizeLayout.Request();
            };
            Build(); Reload();
        }

        public void SetInteractiveResize(bool active)
        {
            resizeLayout.SetInteractive(active);
        }

        int P(int v) { return (int)Math.Round(v * s); }
        protected override Point ScrollToControl(Control activeControl)
        {
            // Layout and busy-state changes must not scroll to a replacement
            // control. Normal keyboard navigation keeps WinForms focus scrolling.
            return building || operationBusy || changingBusy ? AutoScrollPosition : base.ScrollToControl(activeControl);
        }
        void Say(string text, Color c) { message = text; messageColor = c; Build(); }
        public void RefreshGames() { Reload(); }

        void Reload(bool force = false)
        {
            if (closing || IsDisposed || Disposing) return;
            if (discovery.IsBusy) { scanAgain |= force; return; }
            GameDiscovery.Start(discovery, new ScanRequest { Force = force, Extra = extra.ToArray() });
        }

        // ---------------------------------------------------------------- what a row says
        enum Kind { Ready, Working, Update, Attention, NoSpeedUp, Running }
        sealed class RowInfo { public Kind Kind; public string Status, Line; public Color Color; public string Glyph; public bool FixEffects; }

        static bool Fixable(GameInfo g) { return g.Effects == 0; }
        static string Effects(GameInfo g) { return g.Partial && g.Def.EffectsPartial != null ? g.Def.EffectsPartial : g.Def.Effects; }

        static RowInfo Describe(GameInfo g)
        {
            var r = new RowInfo();
            string faster = "Faster: " + Effects(g);
            if (g.Running) { r.Kind = Kind.Running; r.Status = "Running"; r.Color = Dim; r.Glyph = "•"; r.Line = "Close the game to change its setup."; return r; }
            if (!g.CoreOk) { r.Kind = Kind.NoSpeedUp; r.Status = "Won't speed up"; r.Color = Bad; r.Glyph = "×"; r.Line = FirstSentence(g.CoreText); return r; }
            if (g.SetupIncomplete) { r.Kind = Kind.Update; r.Status = "Setup incomplete"; r.Color = Warn; r.Glyph = "!"; r.Line = "Mirror's Edge is missing UnhobbleX setup files. Choose Repair to retry setup."; return r; }
            if (g.State == LoaderState.Outdated) { r.Kind = Kind.Update; r.Status = "UnhobbleX update"; r.Color = Warn; r.Glyph = "!"; r.Line = "Installed files differ from this panel's bundled files."; return r; }
            if (Fixable(g)) { r.Kind = Kind.Attention; r.Status = "PhysX effects are off"; r.Color = Warn; r.Glyph = "!"; r.Line = "Turn them on so there is something to speed up."; r.FixEffects = true; return r; }
            if (g.Working != null) { r.Kind = Kind.Working; r.Status = "Working"; r.Color = Good; r.Glyph = "✓"; r.Line = faster + " · confirmed " + g.Working; return r; }
            r.Kind = Kind.Ready; r.Status = "Ready to play"; r.Color = Good; r.Glyph = "✓";
            r.Line = g.Def.AppId == 17410 ? "UnhobbleX and UnhobbleX+ accelerate particle collisions. UnhobbleX Max adds action effects and flight."
                   : g.Def.AppId == 49520 ? "UnhobbleX accelerates particle collision; UnhobbleX+ adds liquids and sparks; UnhobbleX Max adds flight." : "";
            return r;
        }
        static string FirstSentence(string t) { int i = t.IndexOf(". "); return i > 0 ? t.Substring(0, i + 1) : t; }

        static string StatusExplanation(GameInfo g, RowInfo info)
        {
            // Native hover tips do not consistently wrap across Windows versions.
            // Explicit paragraphs and short lines keep hover and click help readable.
            string text = StatusExplanationText(g, info).Replace(". ", ".\n\n");
            var formatted = new StringBuilder();
            foreach (string paragraph in text.Split(new[] { "\n\n" }, StringSplitOptions.None))
            {
                if (formatted.Length > 0) formatted.Append("\n\n");
                int width = 0;
                foreach (string word in paragraph.Split(' '))
                {
                    if (width > 0 && width + 1 + word.Length > 55) { formatted.Append('\n'); width = 0; }
                    if (width > 0) { formatted.Append(' '); ++width; }
                    formatted.Append(word); width += word.Length;
                }
            }
            return formatted.ToString();
        }
        static string StatusExplanationText(GameInfo g, RowInfo info)
        {
            switch (info.Status)
            {
                case "Ready to play": return "UnhobbleX is installed and ready. Start the game normally; Live monitor will connect automatically.";
                case "Working": return "Parallel physics was recorded in a previous run" + (g.Working != null ? " on " + g.Working : "") + ". Open Live monitor to see current FPS and physics activity.";
                case "PhysX effects are off": return "Extra PhysX effects are switched off. Close the game and choose Turn effects on, or enable PhysX in the game's graphics settings.";
                case "UnhobbleX update": return "This game's UnhobbleX files need updating to the version bundled with this panel. Close the game and choose Update or Set up & update all. After updating, choose Play to start the game.";
                case "Won't speed up": return "The game's PhysX runtime is missing or unsupported. Open Details from the three-dot menu to see the detected build and what to change.";
                case "Running": return "Watch the game in Live monitor. Close it before updating, removing UnhobbleX or changing its settings files.";
                default: return info.Line;
            }
        }

        ToolStripDropDown CreateStatusHelp(Control anchor, string explanation)
        {
            int width = Math.Min(P(360), Screen.FromControl(anchor).WorkingArea.Width - P(32));
            var label = new Label { Text=explanation, Font=smallFont, AutoSize=true,
                MaximumSize=new Size(width,0), Padding=new Padding(P(12)),
                BackColor=SystemColors.Info, ForeColor=SystemColors.InfoText, UseMnemonic=false };
            var popup = new ToolStripDropDown { AutoClose=true, Padding=Padding.Empty, Margin=Padding.Empty };
            popup.Items.Add(new ToolStripControlHost(label) { Margin=Padding.Empty, Padding=Padding.Empty });
            label.Click += delegate { HideStatusHelp(); };
            // WinForms still uses the popup/host after raising Closed. Never call
            // Close again or dispose controls from inside that notification.
            popup.Closed += delegate {
                if (statusPopup == popup) { statusPopup=null; statusPopupTimer.Stop(); }
            };
            return popup;
        }
        void ShowStatusHelp(Control anchor, string explanation)
        {
            if (closing || Disposing || IsDisposed || anchor.IsDisposed || !anchor.IsHandleCreated) return;
            HideStatusHelp(); tips.Hide(anchor);
            if (statusHelpPopup == null || statusHelpPopup.IsDisposed) statusHelpPopup=CreateStatusHelp(anchor,explanation);
            var popup=statusHelpPopup;
            var label=(Label)((ToolStripControlHost)popup.Items[0]).Control;
            label.Text=explanation;
            label.MaximumSize=new Size(Math.Min(P(360),Screen.FromControl(anchor).WorkingArea.Width-P(32)),0);
            statusPopup=popup;
            popup.Show(anchor,new Point(0,anchor.Height));
            if (statusPopup == popup && !popup.IsDisposed && popup.Visible) statusPopupTimer.Start();
        }
        void HideStatusHelp()
        {
            statusPopupTimer.Stop();
            var popup=statusPopup; statusPopup=null;
            if (popup != null && !popup.IsDisposed) popup.Close();
        }

        // ---------------------------------------------------------------- drawing helpers
        Label Text_(Control parent, string text, int x, int y, int w, int h, Color c, Font f)
        {
            var l = new Label { Text = text, ForeColor = c, AutoEllipsis = true, UseMnemonic = false, Font = f, BackColor = Color.Transparent };
            if (text.Length > 40) tips.SetToolTip(l, text);
            l.SetBounds(P(x), P(y), P(w), P(h)); parent.Controls.Add(l); return l;
        }
        Button Btn(Control parent, string text, int x, int y, int w, int h, EventHandler click, bool primary, string tooltip = null)
        {
            var b = new Button { Text = text, FlatStyle = FlatStyle.Flat, Font = primary ? buttonFont : statusFont, UseMnemonic = false, Cursor = Cursors.Hand };
            b.FlatAppearance.BorderColor = primary ? Good : Color.FromArgb(196, 204, 216);
            b.BackColor = primary ? Good : Color.White; b.ForeColor = primary ? Color.White : Ink;
            b.SetBounds(P(x), P(y), P(w), P(h)); b.Click += click; parent.Controls.Add(b);
            if (!string.IsNullOrWhiteSpace(tooltip)) tips.SetToolTip(b, tooltip);
            return b;
        }
        Bitmap Glyph(Color c, string ch, int size)
        {
            string key = "glyph|" + c.ToArgb() + "|" + ch + "|" + size;
            Bitmap cached;
            if (icons.TryGetValue(key, out cached)) return cached;
            var b = new Bitmap(P(size), P(size));
            using (var g = Graphics.FromImage(b)) using (var br = new SolidBrush(c)) using (var f = new Font("Segoe UI Symbol", size * 0.48f, FontStyle.Bold, GraphicsUnit.Pixel))
            {
                g.SmoothingMode = System.Drawing.Drawing2D.SmoothingMode.AntiAlias; g.TextRenderingHint = System.Drawing.Text.TextRenderingHint.AntiAliasGridFit;
                g.ScaleTransform(s, s); g.FillEllipse(br, 0, 0, size - 1, size - 1);
                var sf = new StringFormat { Alignment = StringAlignment.Center, LineAlignment = StringAlignment.Center };
                g.DrawString(ch, f, Brushes.White, new RectangleF(0, 1, size, size), sf);
            }
            icons[key] = b; return b;
        }
        Bitmap PlayIcon()
        {
            var b = new Bitmap(P(12), P(14));
            using (var g = Graphics.FromImage(b)) using (var br = new SolidBrush(Good))
            { g.SmoothingMode = System.Drawing.Drawing2D.SmoothingMode.AntiAlias; g.ScaleTransform(s, s); g.FillPolygon(br, new[] { new PointF(0, 0), new PointF(12, 7), new PointF(0, 14) }); }
            return b;
        }
        // Shell extraction may touch slow disks or invoke shell extensions. Only the
        // worker calls it; rows start with a cached letter tile and keep working.
        static Bitmap LoadGameIcon(string exe,int pixels)
        {
            if(!File.Exists(exe))return null;
            using(var icon=Icon.ExtractAssociatedIcon(exe)) {
                if(icon==null)return null;
                var bitmap=new Bitmap(pixels,pixels);
                try {using(var g=Graphics.FromImage(bitmap)){g.InterpolationMode=System.Drawing.Drawing2D.InterpolationMode.HighQualityBicubic;using(var original=icon.ToBitmap())g.DrawImage(original,0,0,pixels,pixels);}return bitmap;}
                catch {bitmap.Dispose();throw;}
            }
        }
        Bitmap GameIcon(GameInfo game)
        {
            string exe=Path.Combine(game.Dir,game.Def.Exe);Bitmap bitmap;
            if(icons.TryGetValue(exe,out bitmap))return bitmap;
            bitmap=new Bitmap(P(40),P(40));
            using(var g=Graphics.FromImage(bitmap))using(var brush=new SolidBrush(Color.FromArgb(232,236,242)))using(var font=new Font("Segoe UI",16f,FontStyle.Bold,GraphicsUnit.Pixel))using(var format=new StringFormat {Alignment=StringAlignment.Center,LineAlignment=StringAlignment.Center}) {
                g.FillRectangle(brush,0,0,bitmap.Width,bitmap.Height);
                g.DrawString(game.Def.Name.Substring(0,1),font,Brushes.DimGray,new RectangleF(0,0,bitmap.Width,bitmap.Height),format);
            }
            icons[exe]=bitmap;pendingIcons.Add(new IconRequest {Path=exe,Pixels=P(40)});
            return bitmap;
        }
        void StartIcons()
        {
            if(closing || Disposing || IsDisposed || iconWorker.IsBusy || pendingIcons.Count==0)return;
            var requests=pendingIcons.ToArray();pendingIcons.Clear();
            GameDiscovery.Start(iconWorker,requests);
        }
        static string DisplayName(GameDef d) { return d.Name.Replace(" (experimental)", "").Replace(" GOTY", ""); }

        // Rebuild only when discovery or status changes. Resizing reuses native controls,
        // icons, fonts and handlers, including across the narrow-layout breakpoint.
        readonly Panel rows = new BufferedPanel();
        readonly List<GameRow> rowViews = new List<GameRow>();
        Panel header, gpuBanner, checkBanner, foundBanner, footer;
        Label heading, summary, gpuTitle, gpuText, checkTitle, checkText, resultLabel, foundTitle, foundText, emptyLabel, footerNote;
        Button btnAll, btnGpu, btnFound;
        LinkLabel btnAdd, btnRefresh;
        List<GameInfo> batch = new List<GameInfo>();
        string renderedKey;
        sealed class GameRow
        {
            public string Key;
            public Panel Panel;
            public Label Name, Folder, Support, Status;
            public PictureBox Icon, StateIcon;
            public string IconKey;
            public Button Play, More;
            public LinkLabel Fix;
        }

        // The steps that stay outside the panel, listed only while one of them is open.  The NVIDIA GPU case has its own banner with a button.
        List<string> Checklist()
        {
            var l = new List<string>();
            var present = games.FindAll(g => g.Dir != null);
            if (present.Count == 0) return l;
            if (hasNvidia && onGpu == null)
                l.Add("•  Could not read NVIDIA Control Panel's PhysX processor. Make sure it is set to CPU (Configure Surround, PhysX).");
            // one line per game; the same in-game hint is not repeated (Metro 2033 and Last Light share one)
            foreach (var g in present.FindAll(g => g.RuntimeMissing))
                l.Add("✗  " + DisplayName(g.Def) + ": NVIDIA PhysX System Software is missing. Use ••• → Get PhysX… on its row, install it, then press Check again.");
            var setUp = present.FindAll(g => g.State != LoaderState.Original);
            foreach (var g in setUp.FindAll(g => g.Effects == 0))
                l.Add("✗  " + DisplayName(g.Def) + ": PhysX effects are off" + (g.Def.Hint != null ? " (" + g.Def.Hint + ")" : "") + ". Set up & update turns them on where it can.");
            var unknown = setUp.FindAll(g => g.Effects == -1 && g.Def.Hint != null);
            if (unknown.Count > 0)
            {
                l.Add("•  The effects setting could not be read yet. Start each game once, close it and press Check again, or check it in the game:");
                var seen = new List<string>();
                foreach (var g in unknown)
                {
                    string key = g.Def.Hint;
                    if (seen.Contains(key)) continue;
                    seen.Add(key);
                    var names = unknown.FindAll(o => o.Def.Hint == key).ConvertAll(o => DisplayName(o.Def));
                    l.Add("      " + string.Join(" / ", names.ToArray()) + ": " + key);
                }
            }
            return l;
        }

        string RenderKey()
        {
            var key = new StringBuilder().Append(scanned).Append(hasNvidia).Append(onGpu);
            foreach (var g in games) key.Append('|').Append(g.Def.AppId).Append(':').Append(g.Dir).Append(':').Append(g.Steam).Append(g.HasBackup).Append(g.RuntimeMissing)
                .Append(g.State).Append(g.Running).Append(g.CoreOk).Append(g.Partial).Append(g.SetupIncomplete)
                .Append(g.Effects).Append(g.Working).Append(g.LastRunNoWork).Append(g.CoreText);
            return key.ToString();
        }
        LinkLabel Link(Control parent, string text, EventHandler action, string tooltip = null)
        {
            var link = new LinkLabel { Text = text, Font = statusFont, AutoSize = true, LinkColor = Info };
            if (!string.IsNullOrEmpty(tooltip)) tips.SetToolTip(link, tooltip);
            link.LinkClicked += delegate { action(link, EventArgs.Empty); }; parent.Controls.Add(link); return link;
        }
        void Build()
        {
            if (building || closing || IsDisposed || Disposing) return;
            int scroll = Math.Max(0,-AutoScrollPosition.Y), anchorOffset = 0;
            string anchorKey = null, focusKey = null, focusRole = null;
            foreach(var row in rowViews)
            {
                int top=rows.Top+row.Panel.Top;
                if(anchorKey==null && scroll>=rows.Top && top+row.Panel.Height>scroll) { anchorKey=row.Key; anchorOffset=top-scroll; }
                if(row.Play.ContainsFocus) { focusKey=row.Key; focusRole="play"; }
                else if(row.More.ContainsFocus) { focusKey=row.Key; focusRole="more"; }
                else if(row.Status.ContainsFocus) { focusKey=row.Key; focusRole="status"; }
            }
            bool rebuilt=false,geometryChanged=false;
            ControlBoundsBatch changedBounds=null;
            building = true; SuspendLayout(); content.SuspendLayout();
            try
            {
                string key = RenderKey();
                if (renderedKey != key)
                {
                    rebuilt=true;
                    HideStatusHelp();
                    renderedKey = key;
                    content.Controls.Remove(rows);
                    while (content.Controls.Count > 0) { var c = content.Controls[0]; content.Controls.Remove(c); c.Dispose(); }
                    while (rows.Controls.Count > 0) { var c = rows.Controls[0]; rows.Controls.Remove(c); c.Dispose(); }
                    rowViews.Clear();
                    var setUp = games.FindAll(g => g.Dir != null && g.State != LoaderState.Original);
                    var found = games.FindAll(g => g.Dir != null && g.State == LoaderState.Original);
                    var updates = setUp.FindAll(g => g.CoreOk && g.State == LoaderState.Outdated && !g.Running);
                    var effectsOff = setUp.FindAll(g => g.CoreOk && Fixable(g) && !g.Running);
                    // The NVIDIA setting decides CPU or GPU for every game, test scene and benchmark (the panel does not override it).  On the GPU UnhobbleX has no effect and only
                    // shows and records performance; the banner says so and opens the setting.
                    bool gpuSetting = hasNvidia && onGpu == true;
                    int ready = setUp.FindAll(g => { var k = Describe(g).Kind; return k == Kind.Ready || k == Kind.Working; }).Count;
                    batch = new List<GameInfo>(updates);
                    if (setUp.Count == 0) batch.AddRange(found.FindAll(g => g.CoreOk && !g.Running));
                    foreach (var g in effectsOff) if (!batch.Contains(g)) batch.Add(g);

                    header = new BufferedPanel(); content.Controls.Add(header);
                    heading = Text_(header, "Your games", 0, 0, 360, 44, Ink, titleFont);
                    string sub = !scanned ? "Looking for your games…" : setUp.Count == 0 ? (found.Count == 0 ? "No supported games found yet" : found.Count + " supported games found")
                        : setUp.Count + " installed · " + ready + " ready to play" + (updates.Count > 0 ? " · " + updates.Count + " need updates" : "");
                    summary = Text_(header, sub, 0, 46, 360, 44, Dim, subFont);
                    string primary = !scanned ? "Checking games…" : batch.Count == 0 ? "No updates needed" : setUp.Count == 0 ? "Set up all (" + batch.Count + ")" : "Set up & update all (" + batch.Count + ")";
                    btnAll = Btn(header, primary, 0, 0, 270, 46, delegate { DoAll(new List<GameInfo>(batch)); }, batch.Count > 0,
                        "Refresh the UnhobbleX files bundled with this panel and enable PhysX effects where they are off. Running or unsupported games are skipped.");
                    btnAll.Enabled = batch.Count > 0;

                    gpuBanner = null;
                    if (gpuSetting)
                    {
                        string card = Installer.PhysXGpuName();
                        bool noCuda32 = Installer.LacksGpuPhysX(card);
                        gpuBanner = new BufferedPanel { BackColor = Color.FromArgb(255,246,222) }; content.Controls.Add(gpuBanner);
                        gpuTitle = Text_(gpuBanner, noCuda32 ? "GPU PhysX is selected, but this card cannot run it" : "NVIDIA GPU PhysX is selected", 16, 12, 400, 24, Ink, nameFont);
                        gpuText = Text_(gpuBanner, noCuda32
                            ? "NVIDIA Control Panel's PhysX processor names " + card + ". RTX 50-series cards have no 32-bit CUDA, so these games run their PhysX on the CPU anyway, where UnhobbleX speeds it up."
                            : "NVIDIA Control Panel's PhysX processor is " + (card ?? "the graphics card") + ", so games, test scenes and benchmarks run NVIDIA GPU PhysX. UnhobbleX has no effect on GPU PhysX: it only shows and records performance. To use UnhobbleX, set the PhysX processor to CPU, then restart the game.",
                            16, 40, 400, 48, Dim, smallFont);
                        btnGpu = Btn(gpuBanner, "Open NVIDIA Control Panel", 0, 0, 220, 34, delegate { if(operationBusy)return; try { Installer.OpenNvidiaControlPanel(); } catch(Exception ex) { Say(ex.Message,Bad); } }, false,
                            "Open NVIDIA's PhysX processor setting (Configure Surround, PhysX). Choose CPU to make CPU PhysX the default for every game.");
                    }
                    checkBanner = null;
                    var todo = scanned ? Checklist() : new List<string>();
                    if (todo.Count > 0)
                    {
                        checkBanner = new BufferedPanel { BackColor = Color.FromArgb(232,240,252) }; content.Controls.Add(checkBanner);
                        checkTitle = Text_(checkBanner, "Before you play", 16, 12, 400, 24, Ink, nameFont);
                        checkText = Text_(checkBanner, string.Join("\n", todo.ToArray()), 16, 40, 400, 48, Dim, smallFont);
                    }
                    resultLabel = Text_(content, message, 0, 0, 400, 20, messageColor, statusFont); resultLabel.AutoEllipsis = false;
                    content.Controls.Add(rows);
                    foreach (var g in setUp) CreateRow(g, Describe(g));

                    foundBanner = null; emptyLabel = null;
                    if (found.Count > 0)
                    {
                        foundBanner = new BufferedPanel { BackColor = Color.FromArgb(234,247,238) }; content.Controls.Add(foundBanner);
                        foundTitle = Text_(foundBanner, found.Count + (setUp.Count == 0 ? " supported games found" : " more supported games found"), 16, 10, 400, 24, Ink, nameFont);
                        foundText = Text_(foundBanner, string.Join(", ",found.ConvertAll(g => DisplayName(g.Def)).ToArray()),16,38,400,44,Dim,statusFont);
                        var list = new List<GameInfo>(found);
                        btnFound = Btn(foundBanner,"Review setup…",0,0,150,36,delegate { DoSetUpFound(list); },false,
                            "Review the supported games found on this PC and confirm which ones can be set up now.");
                    }
                    else if(scanned && setUp.Count==0) emptyLabel=Text_(content,"No supported game found. Choose a game folder below to check an installation outside Steam.",0,0,400,44,Dim,statusFont);
                    footer = new BufferedPanel(); content.Controls.Add(footer);
                    btnAdd = Link(footer,"Game missing? Choose a folder",delegate { AddFolder(); },"Choose a game installation folder to check a supported game that automatic discovery missed, including installations outside Steam.");
                    btnRefresh = Link(footer,"Check again",delegate { if(operationBusy)return; Say("",Dim); Reload(true); },"Check game folders, installed UnhobbleX files, PhysX settings and running games again.");
                    footerNote = Text_(footer,"Original loader and changed settings files are backed up during setup.",0,0,400,40,Dim,smallFont);
                    content.Enabled = !operationBusy;
                }
                resultLabel.Text=message; resultLabel.ForeColor=messageColor;
                geometryChanged=LayoutContent(out changedBounds);
            }
            // Recalculate the scroll extent after all bounds are final. Deferring this
            // leaves an obsolete horizontal scrollbar after a shrink/expand sequence.
            finally {
                content.ResumeLayout(false); ResumeLayout(false);
                try {
                    PerformLayout();
                    foreach(var row in rowViews)
                    {
                        if(row.Key==anchorKey) scroll=rows.Top+row.Panel.Top-anchorOffset;
                        if(rebuilt && row.Key==focusKey && !operationBusy) {
                            Control target=focusRole=="play"?(Control)row.Play:focusRole=="more"?row.More:row.Status;
                            if(target.CanFocus)target.Focus();
                        }
                    }
                    scroll=Math.Max(0,scroll);
                    if(AutoScrollPosition.X!=0 || -AutoScrollPosition.Y!=scroll)AutoScrollPosition=new Point(0,scroll);
                } finally {
                    building=false;
                    if(rebuilt)Invalidate(true);
                    else if(geometryChanged){changedBounds.InvalidateChanges();Invalidate();}
                }
            }
            StartIcons();
        }
        int TextHeight(Label label, int width)
        {
            return TextRenderer.MeasureText(label.Text,label.Font,new Size(Math.Max(1,width),int.MaxValue),TextFormatFlags.WordBreak).Height + P(4);
        }
        bool LayoutContent(out ControlBoundsBatch changes)
        {
            changes=null;
            if(header==null)return false;
            var b = new ControlBoundsBatch();
            changes=b;
            int w=Math.Max(P(200),PanelLayout.ContentWidth(this)-P(48));
            bool narrow=w<P(700); int y=P(14), gap=P(10), x=P(24);
            b.Set(heading,0,0,narrow?w:Math.Max(P(200),w-P(290)),P(44));
            b.Set(summary,0,P(46),narrow?w:Math.Max(P(200),w-P(290)),TextHeight(summary,narrow?w:Math.Max(P(200),w-P(290))));
            b.Set(btnAll,narrow?0:w-P(270),narrow?b.Get(summary).Bottom+P(10):P(6),Math.Min(w,P(270)),P(46));
            int headerH=Math.Max(b.Get(summary).Bottom,b.Get(btnAll).Bottom)+gap;
            b.Set(header,x,y,w,headerH); y+=headerH;
            if(gpuBanner!=null)
            {
                int textW=w-P(32);
                b.Set(gpuTitle,P(16),P(12),textW,TextHeight(gpuTitle,textW));
                b.Set(gpuText,P(16),b.Get(gpuTitle).Bottom+P(4),textW,TextHeight(gpuText,textW));
                b.Set(btnGpu,P(16),b.Get(gpuText).Bottom+P(10),Math.Min(textW,P(220)),P(34));
                int bannerH=b.Get(btnGpu).Bottom+P(12);
                b.Set(gpuBanner,x,y,w,bannerH);y+=bannerH+gap;
            }
            if(checkBanner!=null)
            {
                int textW=w-P(32);
                b.Set(checkTitle,P(16),P(12),textW,TextHeight(checkTitle,textW));
                b.Set(checkText,P(16),b.Get(checkTitle).Bottom+P(4),textW,TextHeight(checkText,textW));
                int checkH=b.Get(checkText).Bottom+P(12);
                b.Set(checkBanner,x,y,w,checkH);y+=checkH+gap;
            }
            resultLabel.Visible=message.Length>0;
            if(resultLabel.Visible){int resultH=TextHeight(resultLabel,w);b.Set(resultLabel,x,y,w,resultH);y+=resultH+gap;}
            int rowY=0, rowsTop=y;
            // Wide rows: size the status column to its longest label (at most 160) and use a compact Play button,
            // so the game name, path and support text keep the room that a fixed status column used to take.
            int statusW=P(80);
            foreach(var r in rowViews)statusW=Math.Max(statusW,TextRenderer.MeasureText(r.Status.Text,r.Status.Font).Width+P(10));
            statusW=Math.Min(statusW,P(160));
            int playW=P(120), moreW=P(40), btnGap=P(8);
            int statusX0=w-playW-btnGap-moreW-P(16)-statusW-P(32);
            foreach(var r in rowViews)
            {
                int textX=P(50), textW=narrow?w-textX-P(8):Math.Max(P(100),statusX0-textX-P(12));
                b.Set(r.Icon,P(6),P(8),P(32),P(32));
                b.Set(r.Name,textX,P(4),textW,P(24));
                b.Set(r.Folder,textX,P(28),textW,P(17));
                b.Set(r.Support,textX,P(45),textW,P(18));
                int statusX=narrow?textX:statusX0, statusY=narrow?P(70):P(12);
                b.Set(r.StateIcon,statusX,statusY,P(24),P(24));
                // Keep the status label's native window clear of the Play button.
                // Transparent labels still paint their background over overlapping siblings.
                int statusWidth=narrow?Math.Min(P(210),w-statusX-P(40)):statusW;
                b.Set(r.Status,statusX+P(32),statusY,statusWidth,P(26));
                if(r.Fix!=null)b.Set(r.Fix,statusX+P(32),statusY+P(30),r.Fix.Width,r.Fix.Height);
                int buttonY=narrow?statusY+P(r.Fix!=null?60:32):P(12);
                int playWidth=narrow?Math.Min(P(150),w-textX-P(56)):playW;
                b.Set(r.Play,narrow?textX:w-playW-btnGap-moreW,buttonY,playWidth,P(34));
                b.Set(r.More,narrow?textX+playWidth+P(8):w-P(40),buttonY,P(40),P(34));
                int rowH=narrow?buttonY+P(34)+P(8):P(70);
                b.Set(r.Panel,0,rowY,w,rowH);rowY+=rowH;
            }
            b.Set(rows,x,rowsTop,w,rowY); y+=rowY;
            if(foundBanner!=null)
            {
                y+=gap;
                int fw=narrow?w-P(32):w-P(200);
                b.Set(foundTitle,P(16),P(12),fw,TextHeight(foundTitle,fw));
                b.Set(foundText,P(16),b.Get(foundTitle).Bottom+P(4),fw,TextHeight(foundText,fw));
                b.Set(btnFound,narrow?P(16):w-P(166),narrow?b.Get(foundText).Bottom+P(10):P(18),Math.Min(P(150),w-P(32)),P(36));
                int foundH=Math.Max(b.Get(foundText).Bottom,b.Get(btnFound).Bottom)+P(12);
                b.Set(foundBanner,x,y,w,foundH);y+=foundH;
            }
            if(emptyLabel!=null){y+=gap;int emptyH=TextHeight(emptyLabel,w);b.Set(emptyLabel,x,y,w,emptyH);y+=emptyH;}
            y+=gap;
            b.Set(btnAdd,0,0,btnAdd.Width,btnAdd.Height);
            b.Set(btnRefresh,narrow?0:btnAdd.Width+P(24),narrow?btnAdd.Height+P(10):0,btnRefresh.Width,btnRefresh.Height);
            b.Set(footerNote,0,Math.Max(b.Get(btnAdd).Bottom,b.Get(btnRefresh).Bottom)+P(12),w,TextHeight(footerNote,w));
            int footerH=b.Get(footerNote).Bottom+P(12);b.Set(footer,x,y,w,footerH);y+=footerH;
            b.Set(content,0,AutoScrollPosition.Y,PanelLayout.ContentWidth(this),y);
            bool changed=b.ApplyNative();
            if(AutoScrollMinSize!=new Size(0,y))AutoScrollMinSize=new Size(0,y);
            return changed;
        }
        void CreateRow(GameInfo g, RowInfo info)
        {
            var r=new GameRow { Key=g.Def.AppId+"|"+g.Dir, Panel=new BufferedPanel {BackColor=Color.White} };rows.Controls.Add(r.Panel); rowViews.Add(r);
            r.Panel.Paint+=delegate(object sender,PaintEventArgs e){using(var pen=new Pen(Line))e.Graphics.DrawLine(pen,0,r.Panel.Height-1,r.Panel.Width,r.Panel.Height-1);};
            r.IconKey=Path.Combine(g.Dir,g.Def.Exe);
            r.Icon=new PictureBox {Image=GameIcon(g),SizeMode=PictureBoxSizeMode.Zoom};r.Panel.Controls.Add(r.Icon);
            r.Name=Text_(r.Panel,DisplayName(g.Def),0,0,400,26,Ink,nameFont);
            r.Folder=Text_(r.Panel,g.Dir,0,0,400,18,Dim,smallFont);tips.SetToolTip(r.Folder,g.Dir);
            r.Support=Text_(r.Panel,g.CoreOk?"PhysX supported: "+Effects(g)+(g.Def.AppId==17410?" (experimental).":"."):FirstSentence(g.CoreText),0,0,400,18,g.CoreOk?Dim:Bad,smallFont);
            if (info.Kind == Kind.Working) r.Support.Text += " · confirmed " + g.Working;
            else if (!string.IsNullOrEmpty(info.Line) && info.Kind != Kind.NoSpeedUp)
                r.Support.Text += " · " + info.Line;
            tips.SetToolTip(r.Support,r.Support.Text + "\n" + g.CoreText);
            r.StateIcon=new PictureBox {Image=Glyph(info.Color,info.Glyph,24),SizeMode=PictureBoxSizeMode.Zoom};r.Panel.Controls.Add(r.StateIcon);
            string explanation = StatusExplanation(g, info);
            var statusLink = new LinkLabel { Text=info.Status, Font=statusFont, AutoEllipsis=true, UseMnemonic=false,
                LinkColor=info.Color, ActiveLinkColor=info.Color, VisitedLinkColor=info.Color, LinkBehavior=LinkBehavior.HoverUnderline,
                BackColor=Color.White, Cursor=Cursors.Hand, AccessibleName=DisplayName(g.Def)+": "+info.Status, AccessibleDescription=explanation };
            r.Status=statusLink; r.Panel.Controls.Add(statusLink);
            tips.SetToolTip(statusLink, explanation); tips.SetToolTip(r.StateIcon, explanation);
            statusLink.LinkClicked += delegate { tips.Hide(r.StateIcon); ShowStatusHelp(statusLink,explanation); };
            r.StateIcon.Cursor=Cursors.Hand;
            r.StateIcon.AccessibleName=statusLink.AccessibleName; r.StateIcon.AccessibleDescription=explanation;
            r.StateIcon.Click += delegate { tips.Hide(r.StateIcon); ShowStatusHelp(statusLink,explanation); };
            if(info.FixEffects)r.Fix=Link(r.Panel,"Turn effects on",delegate {DoEffects(g);},"Enable the game's additional PhysX effects using its supported configuration settings. Close the game first; the changed settings are backed up.");
            bool update=g.State==LoaderState.Outdated;
            r.Play=Btn(r.Panel,g.SetupIncomplete?"Repair":update?"Update":"Play",0,0,150,40,delegate {if(update)DoInstall(g);else Play(g);},false,
                g.SetupIncomplete?"Retry Mirror's Edge setup and restore its missing UnhobbleX files.":update?"Update UnhobbleX for this game. When it finishes, choose Play to launch.":"Launch normally using the game's existing display settings, then open Live monitor.");
            r.Play.Enabled=!g.Running;
            r.More=Btn(r.Panel,"•••",0,0,40,40,delegate {if(operationBusy)return;Menu(g,info).Show(r.More,new Point(0,r.More.Height));},false,"Update, details, game folder and remove");
            r.More.AccessibleName="More options for "+DisplayName(g.Def);
        }

        ContextMenuStrip Menu(GameInfo g, RowInfo info)
        {
            var m = new ContextMenuStrip { Font = statusFont, ShowImageMargin = false, ShowItemToolTips = true };
            m.Items.Add(g.SetupIncomplete ? "Repair" : info.Kind == Kind.Update ? "Update" : "Reinstall", null, delegate { DoInstall(g); }).Enabled = !g.Running;
            if (info.FixEffects) m.Items.Add("Turn PhysX effects on", null, delegate { DoEffects(g); });
            if (g.RuntimeMissing) m.Items.Add("Get PhysX…", null, delegate { GetPhysX(g); });
            m.Items.Add("Details…", null, delegate { Details(g); });
            m.Items.Add("Open game folder", null, delegate { try { Process.Start(Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.Windows), "explorer.exe"), "\"" + g.Dir + "\""); } catch (Exception ex) { Say(ex.Message, Bad); } });
            m.Items.Add(new ToolStripSeparator());
            m.Items.Add("Remove UnhobbleX", null, delegate { DoRemove(g); }).Enabled = !g.Running;
            foreach (ToolStripItem item in m.Items) {
                string help = null;
                switch (item.Text) {
                    case "Repair": case "Update": case "Reinstall": help="Install the UnhobbleX version bundled with this panel. Close the game first; original files are backed up."; break;
                    case "Turn PhysX effects on": help="Enable extra PhysX effects. Close the game first; your previous settings are backed up."; break;
                    case "Get PhysX…": help="Open the PhysX System Software download page in your browser. Install it, then return here and choose Check again."; break;
                    case "Details…": help="Show the detected game folder, PhysX core and loader information, including why setup may be unavailable."; break;
                    case "Open game folder": help="Open this game's installation folder in File Explorer."; break;
                    case "Remove UnhobbleX": help="Remove UnhobbleX from this game and restore backed-up original files and settings. Close the game first."; break;
                }
                if (help != null) item.ToolTipText = ReadableToolTip.Wrap(help);
            }
            m.Closed += delegate { BeginInvoke((MethodInvoker)delegate { m.Dispose(); }); };
            return m;
        }

        void Details(GameInfo g)
        {
            string pinned = Path.Combine(g.Dir, "UnhobbleX_PhysX");
            string fx = g.Effects == 1 ? "on" : g.Effects == 0 ? "off" : "not checked";
            MessageBox.Show(this, DisplayName(g.Def) + "\n\nFolder: " + g.Dir + "\nUnhobbleX: " + (g.SetupIncomplete ? "setup incomplete" : g.State == LoaderState.Current ? "installed, current" : g.State == LoaderState.Outdated ? "installed, update available" : "not installed")
                + "\nPhysX: " + g.CoreText + (Directory.Exists(pinned) ? "\nUses the PhysX that came with the game (" + pinned + ")." : "")
                + "\nPhysX effects in the game: " + fx + (g.Def.Hint != null ? " (" + g.Def.Hint + ")" : "")
                + "\nSeen working: " + (g.Working ?? "not yet")
                + (g.LastRunNoWork ? "\nLatest checked log: parallel work was not confirmed. Menus, short runs and small workloads can cause this; it does not establish a fault." : "")
                + "\nLog of the last start: " + Path.Combine(g.Dir, "physx_loader.log"),
                "Details", MessageBoxButtons.OK, MessageBoxIcon.Information);
        }

        // ---------------------------------------------------------------- actions
        // run an action that writes into the game folder; offer a restart as administrator when Windows refuses
        bool changingBusy;
        void SetOperationBusy(bool busy)
        {
            int scroll=Math.Max(0,-AutoScrollPosition.Y);
            changingBusy=true;
            try { operationBusy = busy; content.Enabled = !busy; AutoScrollPosition=new Point(0,scroll); }
            finally { changingBusy=false; }
            if (OperationStateChanged != null) OperationStateChanged(this, EventArgs.Empty);
        }
        public void ExplainBusy() { Say("Setup is still running. Wait for it to finish before closing UnhobbleX.", Warn); }
        void StartOperation(OperationRequest request)
        {
            if (operationBusy || closing) return;
            activeOperation = request;
            SetOperationBusy(true);
            try { GameDiscovery.Start(operation, request); }
            catch { activeOperation = null; SetOperationBusy(false); throw; }
        }
        void OperationError(Exception ex, GameInfo game)
        {
            if (ex is UnauthorizedAccessException) { OfferElevation(); return; }
            if (ex is NoBackupException && game != null)
            {
                string msg = "UnhobbleX has no backup of the original PhysXLoader.dll for " + DisplayName(game.Def) + ", so it cannot put it back itself.\n\n";
                if (game.Steam)
                {
                    if (MessageBox.Show(this, msg + "Steam can restore it: let Steam verify the game's files now?", "Remove", MessageBoxButtons.YesNo, MessageBoxIcon.Question) == DialogResult.Yes)
                    { try { Process.Start("steam://validate/" + game.Def.AppId); Say("Steam is verifying " + DisplayName(game.Def) + ". Press Check again when it has finished.", Warn); } catch (Exception failure) { Say(failure.Message, Bad); } }
                }
                else MessageBox.Show(this, msg + "Repair or reinstall the game to get the original file back.", "Remove", MessageBoxButtons.OK, MessageBoxIcon.Information);
            }
            else Say(ex.Message, Bad);
        }
        void Guarded(GameInfo game, Action action, string done)
        {
            StartOperation(new OperationRequest { Game=game, Message=done, Color=Good,
                Run=delegate(BackgroundWorker worker, OperationRequest request) { action(); } });
        }

        void InstallOne(GameInfo g)
        {
            if (g.Def.AppId == 17410) SceneLauncher.CheckMirrorSetup(g);
            Installer.Install(g);
            if (g.Def.AppId == 17410) SceneLauncher.ConfigureEnhanced(g, false);
            if (g.Def.AppId == 49520 && Installer.Bl2BridgeInstalled(g.Dir)) SceneLauncher.ConfigureEnhanced(g, true);     // the old SDK add-on would take Mode 3 over from the loader
        }

        static string ModeTip(GameInfo g)
        {
            GameDef d = g.Def;
            return d.AppId == 49520 ? " Select UnhobbleX+ for more liquids and sparks, or UnhobbleX Max for the same with maximum particles, unlimited ammo and flight."
                 : d.AppId == 17410 ? " Select UnhobbleX+ for threaded stock effects, or UnhobbleX Max for extra glass and no-clip flight."
                 : d.AppId == 50130 ? " On the verified Classic build, select UnhobbleX+ for adaptive cloth and settled-debris collision sleep." : "";
        }

        void DoInstall(GameInfo g)
        {
            if (operationBusy) return;
            if (!g.CoreOk && MessageBox.Show(this, g.CoreText + "\n\nThe game will still run normally with UnhobbleX in place, it just will not be any faster. Set it up anyway?", g.Def.Name,
                                             MessageBoxButtons.YesNo, MessageBoxIcon.Warning) != DialogResult.Yes) return;
            Guarded(g, delegate { InstallOne(g); },        // unpacking the game's own PhysX takes a few seconds
                           "Done: " + DisplayName(g.Def) + " is set up. Choose Play when you're ready; this panel connects by itself." + ModeTip(g));
        }
        void DoRemove(GameInfo g)
        {
            if (operationBusy) return;
            if (MessageBox.Show(this, "Remove UnhobbleX from " + DisplayName(g.Def) + " and put the game's original files back?", "Remove", MessageBoxButtons.YesNo, MessageBoxIcon.Question) != DialogResult.Yes) return;
            Guarded(g, delegate {
                if (g.Def.AppId == 17410 && File.Exists(Path.Combine(g.Dir, "par_me_install.json"))) SceneLauncher.ConfigureEnhanced(g, true);
                if (g.Def.AppId == 49520 && Installer.Bl2BridgeInstalled(g.Dir)) SceneLauncher.ConfigureEnhanced(g, true);
                Installer.Remove(g);
            }, DisplayName(g.Def) + ": UnhobbleX removed; the original files are back. Shared SDK and other mods are preserved.");
        }
        void DoEffects(GameInfo g)
        {
            if (operationBusy) return;
            if (g.Running) { Say("Close " + DisplayName(g.Def) + " first: it rewrites its settings when it exits.", Warn); return; }
            Guarded(g, delegate { Installer.TurnOnPhysXEffects(g.Def); }, DisplayName(g.Def) + ": PhysX effects are on (a copy of the old settings file was kept).");
        }

        void DoSetUpFound(List<GameInfo> found)
        {
            if (operationBusy) return;
            var ok = found.FindAll(g => g.CoreOk && !g.Running);
            var skip = found.FindAll(g => !g.CoreOk || g.Running);
            if (ok.Count == 0) { Say("None of these can be set up now: " + string.Join("; ", skip.ConvertAll(g => DisplayName(g.Def) + (g.Running ? " is running" : ": " + FirstSentence(g.CoreText))).ToArray()), Warn); return; }
            DoAll(ok, skip);
        }

        // Sets up / updates the games and turns their PhysX effects on where they are off. Asks once, checks first that every folder can be written to, so the
        // administrator question (if any) comes before anything has changed.
        void DoAll(List<GameInfo> targets, List<GameInfo> skipped = null)
        {
            if (operationBusy) return;
            var install = targets.FindAll(g => !g.Running && (g.State != LoaderState.Current));
            var effects = targets.FindAll(g => !g.Running && Fixable(g));
            foreach (var g in install) if (g.Effects == 0 && !effects.Contains(g)) effects.Add(g);
            if (install.Count == 0 && effects.Count == 0) return;
            var text = new StringBuilder();
            var fresh = install.FindAll(g => g.State == LoaderState.Original); var upd = install.FindAll(g => g.State == LoaderState.Outdated);
            if (fresh.Count > 0) text.Append("Set up: " + string.Join(", ", fresh.ConvertAll(g => DisplayName(g.Def)).ToArray()) + "\n");
            if (upd.Count > 0) text.Append("Update: " + string.Join(", ", upd.ConvertAll(g => DisplayName(g.Def)).ToArray()) + "\n");
            if (effects.Count > 0) text.Append("Turn PhysX effects on: " + string.Join(", ", effects.ConvertAll(g => DisplayName(g.Def)).ToArray()) + "\n");
            if (skipped != null && skipped.Count > 0) text.Append("Skipped: " + string.Join(", ", skipped.ConvertAll(g => DisplayName(g.Def) + (g.Running ? " (running)" : " (won't speed up)")).ToArray()) + "\n");
            text.Append("\nThe original files are backed up. Close these games first.");
            if (MessageBox.Show(this, text.ToString(), "Set up UnhobbleX", MessageBoxButtons.OKCancel, MessageBoxIcon.Question) != DialogResult.OK) return;
            StartOperation(new OperationRequest { Run=delegate(BackgroundWorker worker, OperationRequest request) {
                // Unique probe names cannot overwrite a user's file. Fail the preflight
                // before any installations if a folder cannot be written to.
                foreach (var g in install) {
                    Installer.EnsureClosed(g.Def);
                    string probe=Path.Combine(g.Dir,"unhobblex_write_test_"+Guid.NewGuid().ToString("N")+".tmp");
                    try { using(File.Open(probe,FileMode.CreateNew,FileAccess.Write)) {} }
                    finally { if(File.Exists(probe))File.Delete(probe); }
                }
                var done=new List<string>(); var failed=new List<string>();
                var failedInstall=new HashSet<GameInfo>();
                foreach(var g in install) {
                    worker.ReportProgress(0,"Setting up "+DisplayName(g.Def)+" …");
                    try { InstallOne(g);done.Add(DisplayName(g.Def)); }
                    catch(Exception ex) { failedInstall.Add(g);failed.Add(DisplayName(g.Def)+": "+ex.Message); }
                }
                foreach(var g in effects) {
                    if(failedInstall.Contains(g))continue;
                    try { Installer.TurnOnPhysXEffects(g.Def);if(!done.Contains(DisplayName(g.Def)))done.Add(DisplayName(g.Def)); }
                    catch(Exception ex) { done.Remove(DisplayName(g.Def));failed.Add(DisplayName(g.Def)+" settings: "+ex.Message); }
                }
                request.Message=(done.Count>0?"Done: "+string.Join(", ",done.ToArray())+". Start a game; this panel connects by itself.":"")
                    +(failed.Count>0?(done.Count>0?"\n":"")+"Not done: "+string.Join("; ",failed.ToArray()):"");
                request.Color=failed.Count>0?Warn:Good;
            }});
        }

        void OfferElevation()
        {
            if (MessageBox.Show(this, "Windows does not let this program write into the game's folder.\n\nRestart UnhobbleX as administrator and try again?", "Administrator rights needed",
                                MessageBoxButtons.YesNo, MessageBoxIcon.Question) != DialogResult.Yes) return;
            try { Process.Start(new ProcessStartInfo(Application.ExecutablePath, "--games") { Verb = "runas", UseShellExecute = true }); Application.Exit(); }
            catch (Exception) { Say("Not restarted (administrator rights were not granted).", Bad); }
        }

        internal static ProcessStartInfo PlayStartInfo(GameInfo g) {
            return g.Steam ? new ProcessStartInfo("steam://rungameid/"+g.Def.AppId) {UseShellExecute=true}
                : new ProcessStartInfo(Path.Combine(g.Dir,g.Def.Exe),g.Def.Args??"") {WorkingDirectory=g.Dir,UseShellExecute=true};
        }
        void Play(GameInfo g)
        {
            if (operationBusy) return;
            try
            {
                Process.Start(PlayStartInfo(g));
                Say("Starting " + DisplayName(g.Def) + " …", Good);
            }
            catch (Exception ex) { Say(ex.Message, Bad); }
        }

        void GetPhysX(GameInfo g)
        {
            if (operationBusy) return;
            try { Process.Start(Installer.PhysXDownload); Say("Install the PhysX System Software, then press Check again.", Warn); }
            catch (Exception ex) { Say(ex.Message, Bad); }
        }

        void AddFolder()
        {
            if (operationBusy) return;
            var path = FolderPicker.Pick(this, "Choose the game's folder (the one that contains its .exe)",
                "Choose the folder of a supported game, e.g. Borderlands 2, Metro 2033, Mafia II or the Cryostasis Tech Demo (the one that contains the game's .exe).");
            if (path == null) return;
            var g = Installer.Identify(path);
            if (g == null) { Say("No supported game found in that folder (it needs the game's .exe).", Bad); return; }
            Installer.RememberFolder(g.Dir); extra.Add(g);
            GameDiscovery.Invalidate();
            for (int i = 0; i < games.Count; i++) if (games[i].Def == g.Def) games[i] = g;
            Say(DisplayName(g.Def) + " found.", Good);
        }

        protected override void Dispose(bool disposing)
        {
            if (disposing)
            {
                closing = true; HideStatusHelp();
                if (statusHelpPopup != null) { statusHelpPopup.Dispose(); statusHelpPopup=null; }
                statusPopupTimer.Dispose(); discovery.Dispose(); iconWorker.Dispose(); operation.Dispose(); resizeLayout.Dispose(); tips.Dispose();
            }
            // Hidden child controls can still create their native handles during teardown.
            // Keep their shared fonts and images alive until that teardown has finished.
            base.Dispose(disposing);
            if(disposing){
                foreach (var f in new[] { titleFont, subFont, nameFont, statusFont, buttonFont, smallFont }) f.Dispose();
                foreach (var b in icons.Values) b.Dispose();
            }
        }
    }

    // The Explorer-style folder picker (Vista+ IFileOpenDialog in folder mode). .NET Framework's FolderBrowserDialog
    // only offers the old tree dialog; the classic one is still the fallback if the COM dialog can't be created.
    static class FolderPicker
    {
        public static string Pick(IWin32Window owner, string title, string fallbackDescription)
        {
            IFileDialog d = null;
            try { d = (IFileDialog)new FileOpenDialogRCW(); }
            catch (Exception) { }
            if (d == null)
                using (var f = new FolderBrowserDialog { Description = fallbackDescription, ShowNewFolderButton = false })
                    return f.ShowDialog(owner) == DialogResult.OK ? f.SelectedPath : null;
            try
            {
                uint opts; d.GetOptions(out opts);
                d.SetOptions(opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST | FOS_NOCHANGEDIR);
                d.SetTitle(title);
                if (d.Show(owner != null ? owner.Handle : IntPtr.Zero) != 0) return null;   // cancelled (or failed)
                IShellItem item; d.GetResult(out item);
                string path; item.GetDisplayName(SIGDN_FILESYSPATH, out path);
                Marshal.ReleaseComObject(item);
                return path;
            }
            finally { Marshal.ReleaseComObject(d); }
        }

        const uint FOS_NOCHANGEDIR = 0x8, FOS_PICKFOLDERS = 0x20, FOS_FORCEFILESYSTEM = 0x40, FOS_PATHMUSTEXIST = 0x800;
        const uint SIGDN_FILESYSPATH = 0x80058000;

        [ComImport, Guid("DC1C5A9C-E88A-4dde-A5A1-60F82A20AEF7")] class FileOpenDialogRCW { }

        [ComImport, Guid("42f85136-db7e-439c-85f1-e4075d135fc8"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
        interface IFileDialog
        {
            [PreserveSig] int Show(IntPtr parent);
            void SetFileTypes(uint count, IntPtr specs);
            void SetFileTypeIndex(uint index);
            void GetFileTypeIndex(out uint index);
            void Advise(IntPtr events, out uint cookie);
            void Unadvise(uint cookie);
            void SetOptions(uint fos);
            void GetOptions(out uint fos);
            void SetDefaultFolder(IShellItem item);
            void SetFolder(IShellItem item);
            void GetFolder(out IShellItem item);
            void GetCurrentSelection(out IShellItem item);
            void SetFileName([MarshalAs(UnmanagedType.LPWStr)] string name);
            void GetFileName([MarshalAs(UnmanagedType.LPWStr)] out string name);
            void SetTitle([MarshalAs(UnmanagedType.LPWStr)] string title);
            void SetOkButtonLabel([MarshalAs(UnmanagedType.LPWStr)] string text);
            void SetFileNameLabel([MarshalAs(UnmanagedType.LPWStr)] string label);
            void GetResult(out IShellItem item);
        }

        [ComImport, Guid("43826D1E-E718-42EE-BC55-A1E261C37BFE"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
        interface IShellItem
        {
            void BindToHandler(IntPtr pbc, ref Guid bhid, ref Guid riid, out IntPtr ppv);
            void GetParent(out IShellItem parent);
            void GetDisplayName(uint sigdn, [MarshalAs(UnmanagedType.LPWStr)] out string name);
            void GetAttributes(uint mask, out uint attribs);
            void Compare(IShellItem other, uint hint, out int order);
        }
    }
}
