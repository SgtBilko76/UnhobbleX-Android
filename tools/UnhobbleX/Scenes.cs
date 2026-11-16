using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Security.AccessControl;
using System.Security.Cryptography;
using System.Security.Principal;
using System.Text;
using System.Web.Script.Serialization;
using System.Windows.Forms;

namespace UnhobbleX
{
    public class TestScene
    {
        public string Id, Game, Name, Route, Description, Kind;
        public int MinimumSeconds, SegmentStartSeconds, SegmentDurationSeconds;
        public bool Verified;
        public override string ToString() { return Name; }
    }

    // A recorded BL2 demo take embedded as Take.<file>.json (scripts/takes/bl2_<name>.json in the source; tools/UnhobbleX/build.bat lists each one).
    public class SceneTake
    {
        public string Resource, Map, Title, ModeSchedule;
        public double Duration;
    }

    static class SceneLauncher
    {
        public static readonly string[] DisplayModes = { "window1080", "window720", "fullscreen" };
        public static string DisplayName(string mode) { return mode=="fullscreen"?"Fullscreen · max graphics settings":mode=="window720"?"720p windowed · free mouse":"1080p windowed · free mouse"; }
        public static void ConfigureBackgroundLaunch(CheckBox toggle, ReadableToolTip tips) {
            toggle.Text="Open behind other windows"; toggle.Checked=false;
            tips.SetToolTip(toggle,"Start windowed scenes behind other apps without taking keyboard focus. Off by default: the game opens in front. Applies to the next launch. Fullscreen opens normally. Video recording needs the game visible and turns this option off.");
        }
        public static void ConfigureDisplay(ComboBox picker, ReadableToolTip tips) {
            foreach(string mode in DisplayModes)picker.Items.Add(DisplayName(mode)); picker.SelectedIndex=0;
            tips.SetToolTip(picker,"Choose the test display mode. Windowed tests start with the mouse free: click inside the game to capture it, then press Esc to release it again. Switching away also releases the mouse; the game keeps running while you use the panel. Fullscreen uses the main monitor's desktop resolution and normal mouse capture, and each game's highest graphics settings, anti-aliasing included (Metro: Last Light's level starts keep yours). Original display and graphics settings are restored after the test.");
        }
        public static TestScene[] Catalog()
        {
            using (var stream = Assembly.GetExecutingAssembly().GetManifestResourceStream("SceneCatalog.json"))
            {
                if (stream == null) throw new IOException("The scene catalog is missing from this build.");
                using (var reader = new StreamReader(stream)) return new JavaScriptSerializer().Deserialize<TestScene[]>(reader.ReadToEnd());
            }
        }

        public static SceneTake[] Takes()
        {
            var assembly = Assembly.GetExecutingAssembly(); var takes = new List<SceneTake>();
            foreach (var name in assembly.GetManifestResourceNames().Where(n => n.StartsWith("Take.") && n.EndsWith(".json")).OrderBy(n => n))
                try {
                    using (var stream = assembly.GetManifestResourceStream(name)) using (var reader = new StreamReader(stream)) {
                        var take = new JavaScriptSerializer { MaxJsonLength = 16 * 1024 * 1024 }.Deserialize<Dictionary<string, object>>(reader.ReadToEnd());
                        object kind, map, title, duration, schedule;
                        if (!take.TryGetValue("kind", out kind) || (kind as string) != "bl2-demo-take" || !take.TryGetValue("map", out map) || !(map is string)) continue;
                        take.TryGetValue("mode_schedule", out schedule); take.TryGetValue("title", out title); take.TryGetValue("duration", out duration);
                        takes.Add(new SceneTake { Resource = name, Map = (string)map, Title = title as string, ModeSchedule = schedule as string, Duration = duration == null ? 0 : Convert.ToDouble(duration, System.Globalization.CultureInfo.InvariantCulture) });
                    }
                } catch (Exception) { }                                 // a malformed take is left out of the list, not fatal to the panel
            return takes.ToArray();
        }

        // Scripts are embedded so the distributed UnhobbleX.exe can launch scenes on its own.
        // They run with this process's rights, so when the panel is elevated they must come from a folder that only administrators can write:
        // an unelevated program of the same user could otherwise swap a script between extraction and launch and run it as administrator.
        static string ExtractScripts()
        {
            var assembly = Assembly.GetExecutingAssembly();
            string id = assembly.ManifestModule.ModuleVersionId.ToString("N"), dir;
            if (IsElevated()) {
                string root = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.CommonApplicationData), "UnhobbleX");
                string scenes = Path.Combine(root, "scenes");
                dir = Path.Combine(scenes, id);
                EnsureAdministratorsOnlyDirectory(root); EnsureAdministratorsOnlyDirectory(scenes); EnsureAdministratorsOnlyDirectory(dir);
            }
            else {
                dir = Path.Combine(Path.GetTempPath(), "UnhobbleX", "scenes", id);
                Directory.CreateDirectory(dir);
            }
            foreach (var name in new[] { "SceneCatalog.json", "FixPhysx_SceneLauncher.ps1", "ArkhamGOTY_Benchmark_Direct_TEST.ps1", "ArkhamCity_Benchmark.ps1", "BL2_StressScene.ps1", "BL2_EnableEnhanced.ps1", "Cryo_TestScene.ps1", "Mafia2_TestMode3.ps1", "PhysXCallCapture.cs", "Metro_TestScene.ps1" })
                using (var input = assembly.GetManifestResourceStream(name))
                {
                    if (input == null) throw new IOException("The scene launcher is missing from this build: " + name);
                    WriteVerified(input, Path.Combine(dir, name));
                }
            foreach (var name in new[] { "ME_EnableEnhanced.ps1", "ME_TestMode3.ps1", "me_glass_asset.ps1", "me_quick_launch.ps1" }) {
                using (var input = assembly.GetManifestResourceStream(name)) {
                    if (input == null) throw new IOException("Missing Mirror's Edge resource: " + name);
                    string outputPath = Path.Combine(dir, name.StartsWith("me_") ? "tools" : "", name);
                    Directory.CreateDirectory(Path.GetDirectoryName(outputPath));
                    WriteVerified(input, outputPath);
                }
            }
            foreach (var name in assembly.GetManifestResourceNames().Where(n => n.StartsWith("Take.") && n.EndsWith(".json")))
                using (var input = assembly.GetManifestResourceStream(name)) {
                    string takes = Path.Combine(dir, "takes"); Directory.CreateDirectory(takes);
                    WriteVerified(input, Path.Combine(takes, name.Substring(5)));
                }
            using (var input = assembly.GetManifestResourceStream("SceneDisplay.ps1")) {
                if(input==null)throw new IOException("Missing scene display profiles");
                string tools=Path.Combine(dir,"tools");Directory.CreateDirectory(tools);
                WriteVerified(input, Path.Combine(tools,"SceneDisplay.ps1"));
            }
            using (var input = assembly.GetManifestResourceStream("GamePaths.ps1")) {
                if (input == null) throw new IOException("Missing game discovery resource");
                string tools = Path.Combine(dir, "tools"); Directory.CreateDirectory(tools);
                WriteVerified(input, Path.Combine(tools, "GamePaths.ps1"));
            }
            // Protected BL2 previews replace and restore the game's loader.
            // Supply the same current DLL even in the standalone distribution.
            using (var input = assembly.GetManifestResourceStream("PhysXLoader.dll")) {
                if (input == null) throw new IOException("This panel does not contain the BL2 preview loader. Rebuild it with PhysXLoader.dll.");
                string loaderDir = Path.Combine(dir, "loader");
                Directory.CreateDirectory(loaderDir);
                WriteVerified(input, Path.Combine(loaderDir, "PhysXLoader.dll"));
            }
            return Path.Combine(dir, "FixPhysx_SceneLauncher.ps1");
        }

        static bool IsElevated()
        {
            try { using (var me = WindowsIdentity.GetCurrent()) return new WindowsPrincipal(me).IsInRole(WindowsBuiltInRole.Administrator); }
            catch (Exception) { return false; }
        }

        // Leaves a file that already holds the embedded bytes alone (a running script may have it open), otherwise writes it and reads it back.
        static void WriteVerified(Stream input, string path)
        {
            byte[] bytes;
            using (var copy = new MemoryStream()) { input.CopyTo(copy); bytes = copy.ToArray(); }
            if (File.Exists(path) && SameBytes(File.ReadAllBytes(path), bytes)) return;
            File.WriteAllBytes(path, bytes);
            if (!SameBytes(File.ReadAllBytes(path), bytes)) throw new IOException("A launcher file changed while it was being written: " + Path.GetFileName(path));
        }

        static bool SameBytes(byte[] a, byte[] b)
        {
            if (a.Length != b.Length) return false;
            using (var sha = SHA256.Create()) {
                byte[] x = sha.ComputeHash(a), y = sha.ComputeHash(b);
                for (int i = 0; i < x.Length; i++) if (x[i] != y[i]) return false;
            }
            return true;
        }

        // Creates the folder with only SYSTEM and Administrators in its access list. A folder that already exists must be owned by them and
        // list nobody else, otherwise another program prepared it: stop rather than run scripts from it.
        static void EnsureAdministratorsOnlyDirectory(string path)
        {
            var admins = new SecurityIdentifier(WellKnownSidType.BuiltinAdministratorsSid, null);
            var system = new SecurityIdentifier(WellKnownSidType.LocalSystemSid, null);
            if (!Directory.Exists(path)) {
                var security = new DirectorySecurity();
                security.SetAccessRuleProtection(true, false);
                foreach (var sid in new[] { admins, system })
                    security.AddAccessRule(new FileSystemAccessRule(sid, FileSystemRights.FullControl, InheritanceFlags.ContainerInherit | InheritanceFlags.ObjectInherit, PropagationFlags.None, AccessControlType.Allow));
                try { security.SetOwner(admins); Directory.CreateDirectory(path, security); }   // a policy that makes the creator the owner would let this user's unelevated programs rewrite the list
                catch (Exception ex) { if (!(ex is UnauthorizedAccessException || ex is IOException || ex is InvalidOperationException)) throw; security.SetOwner(WindowsIdentity.GetCurrent().User); Directory.CreateDirectory(path, security); }
            }
            var actual = Directory.GetAccessControl(path);
            var owner = actual.GetOwner(typeof(SecurityIdentifier)) as SecurityIdentifier;
            bool trusted = actual.AreAccessRulesProtected && owner != null && (owner.Equals(admins) || owner.Equals(system));
            foreach (FileSystemAccessRule rule in actual.GetAccessRules(true, false, typeof(SecurityIdentifier)))
                if (rule.AccessControlType == AccessControlType.Allow && !rule.IdentityReference.Equals(admins) && !rule.IdentityReference.Equals(system)) trusted = false;
            if (!trusted) throw new UnauthorizedAccessException(path + " is not private to administrators. Delete it as an administrator and try again.");
        }

        static string PowerShellPath { get { return Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.System), @"WindowsPowerShell\v1.0\powershell.exe"); } }

        public static void ConfigureEnhanced(GameInfo game, bool remove)
        {
            RunEnhancedSetup(game, remove, false);
        }

        public static void CheckMirrorSetup(GameInfo game)
        {
            RunEnhancedSetup(game, false, true);
        }

        static void RunEnhancedSetup(GameInfo game, bool remove, bool dryRun)
        {
            string script = Path.Combine(Path.GetDirectoryName(ExtractScripts()), game.Def.AppId == 17410 ? "ME_EnableEnhanced.ps1" : "BL2_EnableEnhanced.ps1");
            var info = new ProcessStartInfo(PowerShellPath, "-NoProfile -NonInteractive -ExecutionPolicy Bypass -File " + Quote(script) + " -GameDirectory " + Quote(game.Dir) + (remove ? " -Remove" : "") + (dryRun ? " -DryRun" : "")) {
                UseShellExecute = false, CreateNoWindow = true, RedirectStandardOutput = true, RedirectStandardError = true
            };
            using (var p = Process.Start(info)) {
                string output = p.StandardOutput.ReadToEnd(), error = p.StandardError.ReadToEnd();
                p.WaitForExit();
                // The script's own message is the first line PowerShell writes for an error; the "At line ..." position block after it is for us, not the player.
                string first = null;
                foreach (string line in error.Split(new[] { '\r', '\n' }, StringSplitOptions.RemoveEmptyEntries)) if (line.Trim().Length > 0) { first = line.Trim(); break; }
                if (p.ExitCode != 0) throw new IOException(first ?? output.Trim());
            }
        }

        static string Quote(string value)
        {
            if (value.IndexOf('"') >= 0) throw new ArgumentException("A launcher path contains a quote.");
            return "\"" + value.TrimEnd('\\') + "\"";
        }

        public static Process Start(TestScene scene, GameInfo game, int seconds, DataReceivedEventHandler output, string hookMode = "all", int previousLauncherPid = 0, string previousCleanupReceipt = null, string cleanupReceipt = null, string displayMode = "window1080", bool backgroundLaunch = false, string take = null, string segmentStopFile = null)
        {
            var preset = take == null ? null : Takes().FirstOrDefault(t => t.Resource == take);
            if(preset != null && !string.IsNullOrEmpty(preset.ModeSchedule)) hookMode = "enhanced";
            string script = ExtractScripts();
            string args = "-NoLogo -NoProfile -NonInteractive -ExecutionPolicy Bypass -File " + Quote(script)
                + " -Game " + scene.Game + " -SceneId " + scene.Id + " -GameDirectory " + Quote(game.Dir)
                + " -ControlPanelPid " + Process.GetCurrentProcess().Id + " -CloseAfterSeconds " + seconds + " -HookMode " + hookMode;
            args += " -RestartRunning";
            if(Array.IndexOf(DisplayModes,displayMode)<0)throw new ArgumentException("Unknown display mode");
            args += " -DisplayMode " + displayMode;
            if(backgroundLaunch && displayMode!="fullscreen")args+=" -BackgroundLaunch";
            if (previousLauncherPid > 0) args += " -PreviousLauncherPid " + previousLauncherPid + " -PreviousCleanupReceipt " + Quote(previousCleanupReceipt);
            if (cleanupReceipt != null) args += " -CleanupReceipt " + Quote(cleanupReceipt);
            if (segmentStopFile != null) args += " -SegmentStopFile " + Quote(segmentStopFile);
            if (take != null) {                                         // a recorded take replays in this run's one mode
                if (!take.StartsWith("Take.") || take.IndexOfAny(Path.GetInvalidFileNameChars()) >= 0) throw new ArgumentException("Invalid take");
                args += " -ReplayTrack " + Quote(Path.Combine(Path.GetDirectoryName(script), "takes", take.Substring(5))) + " -ReplayModes " + hookMode;
            }
            var p = new Process { StartInfo = new ProcessStartInfo(PowerShellPath, args) {
                UseShellExecute = false, CreateNoWindow = true, RedirectStandardOutput = true, RedirectStandardError = true
            } };
            p.OutputDataReceived += output; p.ErrorDataReceived += output;
            try { p.Start(); p.BeginOutputReadLine(); p.BeginErrorReadLine(); return p; }
            catch { p.Dispose(); throw; }
        }
    }

    // Composited painting renders the list, description and buttons off-screen together,
    // so resizing does not flash their native white backgrounds.
    sealed class ComposedContentPanel : Panel
    {
        public ComposedContentPanel() { DoubleBuffered = true; ResizeRedraw = true; }
        protected override CreateParams CreateParams { get { var cp = base.CreateParams; cp.ExStyle |= 0x02000000; return cp; } }
    }

    sealed class SteadyListBox : ListBox
    {
        public SteadyListBox() { DoubleBuffered = true; ResizeRedraw = true; }
    }

    sealed class SteadyLabel : Label
    {
        public SteadyLabel() { DoubleBuffered = true; }
    }

    class ScenesView : UserControl
    {
        readonly Panel content = new ComposedContentPanel();
        readonly ResizeLayoutScheduler resizeLayout;
        ControlBoundsBatch layoutBounds;
        bool layingOut;
        readonly Label title = new Label(), path = new Label(), details = new SteadyLabel(), status = new Label(), options = new Label();
        readonly ComboBox gamePicker = new ComboBox { DropDownStyle = ComboBoxStyle.DropDownList };
        readonly Label displayLabel = new Label { Text="Display" };
        readonly ComboBox displayPicker = new ComboBox { DropDownStyle=ComboBoxStyle.DropDownList };
        readonly CheckBox backgroundLaunch = new CheckBox();
        readonly ListBox scenePicker = new SteadyListBox { IntegralHeight = false };
        readonly Button launch = new Button(), refresh = new Button();
        readonly NumericUpDown duration = new NumericUpDown { Minimum = 10, Maximum = 3600, Value = 70 };
        readonly CheckBox autoClose = new CheckBox { Text = "Auto-close", Checked = false };
        readonly Label modeLabel = new Label { Text = "Stress test mode" };
        readonly ComboBox modePicker = new ComboBox { DropDownStyle = ComboBoxStyle.DropDownList };
        // Shown while the NVIDIA setting names a card that can run GPU PhysX: the scene then runs NVIDIA GPU PhysX (the setting decides; the panel does not override it), where
        // UnhobbleX has no effect.  The link opens the setting.
        readonly LinkLabel gpuNote = new LinkLabel { Text = "PhysX runs on the graphics card (NVIDIA Control Panel setting). UnhobbleX has no effect there, it only shows and records performance. Open NVIDIA Control Panel to switch PhysX to the CPU.", ForeColor = Color.FromArgb(86, 100, 30) };
        bool gpuAvailable; DateTime gpuChecked;
        readonly Timer poll = new Timer { Interval = 250 };
        readonly ReadableToolTip tips = new ReadableToolTip { InitialDelay = 450, ReshowDelay = 100, AutoPopDelay = 15000, ShowAlways = true };
        readonly StringBuilder log = new StringBuilder(); readonly object logLock = new object();
        readonly TestScene[] catalog;
        List<GameInfo> found = new List<GameInfo>();
        Process runner; bool refreshing; volatile bool launchPending;
        sealed class RunOutput { public int ClosedStreams; public DateTime DrainDeadline; }
        RunOutput runOutput;
        readonly BackgroundWorker discovery=new BackgroundWorker();
        bool scanAgain,closing;
        TestScene pendingScene;
        int runnerAppId; string cleanupReceipt; DateTime nextScan;
        float scale = 1f;
        public event EventHandler RunStateChanged;
        public bool IsBusy {get{return runner!=null || launchPending;}}

        sealed class Choice
        {
            public string Game, Name; public int AppId;
            public override string ToString() { return Name; }
        }

        public ScenesView()
        {
            resizeLayout = new ResizeLayoutScheduler(this, LayoutPage);
            Font = new Font("Segoe UI", 9f); AutoScaleMode = AutoScaleMode.None; AutoScroll = true;
            BackColor = Color.FromArgb(244, 246, 249); ForeColor = Color.FromArgb(35, 44, 58);
            using (var g = CreateGraphics()) scale = g.DpiX / 96f;
            title.Text = "PhysX test scenes"; title.Font = new Font("Segoe UI", 14f, FontStyle.Bold);
            path.AutoEllipsis = true; path.ForeColor = Color.DimGray;
            details.BackColor = Color.White; details.Padding = new Padding(P(12));
            status.ForeColor = Color.DimGray; status.AutoEllipsis = true;
            path.TextChanged += delegate { tips.SetToolTip(path, path.Text); };
            status.TextChanged += delegate { tips.SetToolTip(status, status.Text); };
            options.Text = "Close the game after (seconds)";
            launch.Text = "Launch selected scene"; launch.FlatStyle = FlatStyle.Flat;
            launch.BackColor = Color.FromArgb(34, 139, 80); launch.ForeColor = Color.White;
            launch.Font = new Font(Font, FontStyle.Bold);
            refresh.Text = "Refresh";
            tips.SetToolTip(gamePicker, "Choose a game to see its test scenes. Set it up in Games / install first.");
            tips.SetToolTip(scenePicker, "Choose a map or test. The description lists its setup and whether the scene has been tested.");
            tips.SetToolTip(duration, "How long to run the scene, including loading. The game closes and your settings are restored afterward. Some scenes have a minimum run time.");
            tips.SetToolTip(options, tips.GetToolTip(duration));
            tips.SetToolTip(autoClose,"Close the game after the selected number of seconds. Off by default: close the game yourself when finished, then its temporary settings are restored. Benchmarks still finish their recorded runs automatically.");
            duration.Enabled=false;
            autoClose.CheckedChanged+=delegate {duration.Enabled=autoClose.Enabled && autoClose.Checked;};
            tips.SetToolTip(modePicker, "Starting mode for the stress test:\nOriginal PhysX: the game's own physics.\nCollision only: SPH interaction disabled.\nUnhobbleX: identical physics across threads.\nUnhobbleX+: better effects and speed (experimental).\n\nKeep this mode for the whole run so the results stay comparable.");
            tips.SetToolTip(modeLabel, tips.GetToolTip(modePicker));
            tips.SetToolTip(launch, "Start this scene, restarting the game if needed. Test equipment and settings are temporary; your saves and settings are backed up and restored after exit.");
            tips.SetToolTip(refresh, "Rescan game installations and running processes, then refresh which scenes can be launched.");
            SceneLauncher.ConfigureDisplay(displayPicker,tips);tips.SetToolTip(displayLabel,tips.GetToolTip(displayPicker));
            SceneLauncher.ConfigureBackgroundLaunch(backgroundLaunch,tips);
            backgroundLaunch.CheckedChanged+=delegate{UpdateSelection();};
            { const string link = "Open NVIDIA Control Panel"; int at = gpuNote.Text.IndexOf(link); gpuNote.Links.Clear(); gpuNote.Links.Add(at, link.Length); }
            gpuNote.LinkClicked += delegate { try { Installer.OpenNvidiaControlPanel(); } catch (Exception ex) { status.Text = ex.Message; } };
            tips.SetToolTip(gpuNote, ModeView.GpuNoEffect);
            displayPicker.SelectedIndexChanged+=delegate{UpdateSelection();};
            Controls.Add(content); content.Controls.AddRange(new Control[] { title, path, details, status, options, gamePicker, scenePicker, launch, refresh, duration, autoClose, modeLabel, modePicker, displayLabel, displayPicker, backgroundLaunch, gpuNote });
            modePicker.Items.AddRange(new object[] { "Original PhysX", "Collision only (diagnostic)", "UnhobbleX (collision + SPH)", "UnhobbleX+ (experimental)" }); modePicker.SelectedIndex = 2;
            catalog = SceneLauncher.Catalog();
            gamePicker.Items.Add(new Choice { Game = "Arkham", Name = "Batman: Arkham Asylum GOTY", AppId = 35140 });
            gamePicker.Items.Add(new Choice { Game = "ArkhamCity", Name = "Batman: Arkham City GOTY", AppId = 200260 });
            gamePicker.Items.Add(new Choice { Game = "BL2", Name = "Borderlands 2", AppId = 49520 });
            gamePicker.Items.Add(new Choice { Game = "ME", Name = "Mirror's Edge", AppId = 17410 });
            gamePicker.Items.Add(new Choice { Game = "Mafia2", Name = "Mafia II Classic", AppId = 50130 });
            gamePicker.Items.Add(new Choice { Game = "Metro2033", Name = "Metro 2033", AppId = 43110 });
            gamePicker.Items.Add(new Choice { Game = "MetroLL", Name = "Metro: Last Light", AppId = 43160 });
            gamePicker.Items.Add(new Choice { Game = "Cryo", Name = "Cryostasis Tech Demo", AppId = 0 });   // not on Steam: Games / install, Add a game folder
            gamePicker.SelectedIndexChanged += delegate { PopulateScenes(); };
            scenePicker.SelectedIndexChanged += delegate { pendingScene=null;UpdateSelection(); };
            modePicker.SelectedIndexChanged += delegate { UpdateSelection(); };
            refresh.Click += delegate { RequestGames(true); };
            discovery.DoWork += delegate(object sender,DoWorkEventArgs e) {e.Result=GameDiscovery.Read((bool)e.Argument);};
            discovery.RunWorkerCompleted += delegate(object sender,RunWorkerCompletedEventArgs e) {
                if(closing || IsDisposed || Disposing)return;
                refresh.Enabled=true;
                if(e.Error!=null)status.Text="Could not find games: "+e.Error.Message;
                else {found=((GameDiscovery.Snapshot)e.Result).Games;if(status.Text=="Checking installed games…")status.Text="";}
                UpdateSelection();
                if(pendingScene!=null) {
                    var requested=pendingScene;pendingScene=null;
                    if(e.Error==null && scenePicker.SelectedItem==requested)Launch();
                }
                if(scanAgain) {scanAgain=false;RequestGames(true);}
            };
            launch.Click += delegate { Launch(); };
            Resize += delegate { if (!layingOut) resizeLayout.Request(); };
            poll.Tick += delegate { PollRun(); };
            gamePicker.SelectedIndex = 0;
            RefreshGames(); LayoutPage();
        }

        int P(int n) { return (int)Math.Round(n * scale); }
        public void SetInteractiveResize(bool active) { resizeLayout.SetInteractive(active); }
        void Place(Control c, int x, int y, int w, int h)
        {
            var bounds = new Rectangle(P(x), P(y), P(Math.Max(1,w)), P(h));
            if (layoutBounds != null) layoutBounds.Set(c,bounds);
            else if (c.Bounds != bounds) c.Bounds = bounds;
        }
        Choice SelectedGame { get { return gamePicker.SelectedItem as Choice; } }
        GameInfo InstalledGame
        {
            get { if (SelectedGame != null) foreach (var g in found) if (g.Def.AppId == SelectedGame.AppId) return g; return null; }
        }

        public void RefreshGames()
        {
            RequestGames(false);
        }
        void RequestGames(bool force)
        {
            if(closing || IsDisposed || Disposing)return;
            if(discovery.IsBusy) {scanAgain|=force;return;}
            refresh.Enabled=false;if(found.Count==0)status.Text="Checking installed games…";
            GameDiscovery.Start(discovery,force);
        }

        public void SelectScene(string game, string id, bool start)
        {
            int gameIndex = -1;
            for (int i = 0; i < gamePicker.Items.Count; i++) if (((Choice)gamePicker.Items[i]).Game == game) gameIndex = i;
            if (gameIndex < 0) throw new ArgumentException("Unknown scene game: " + game);
            gamePicker.SelectedIndex = gameIndex;
            int sceneIndex = -1;
            for (int i = 0; i < scenePicker.Items.Count; i++) if (((TestScene)scenePicker.Items[i]).Id == id) sceneIndex = i;
            if (sceneIndex < 0) throw new ArgumentException("Unknown scene: " + id);
            scenePicker.SelectedIndex = sceneIndex;
            if (start) {
                if(found.Count==0 && discovery.IsBusy)pendingScene=scenePicker.SelectedItem as TestScene;
                else Launch();
            }
        }

        void PopulateScenes()
        {
            refreshing = true; scenePicker.Items.Clear();
            if (SelectedGame != null) foreach (var scene in catalog) if (scene.Game == SelectedGame.Game) scenePicker.Items.Add(scene);
            if (scenePicker.Items.Count > 0) scenePicker.SelectedIndex = 0;
            refreshing = false; UpdateSelection();
        }

        void UpdateSelection()
        {
            if (refreshing) return;
            backgroundLaunch.Enabled=displayPicker.SelectedIndex!=2;
            var scene = scenePicker.SelectedItem as TestScene; var g = InstalledGame;
            path.Text = g == null || g.Dir == null ? "Game not found. Locate it in Games / install, then press Refresh." : g.Dir;
            launch.Enabled = scene != null && g != null && g.Dir != null && !launchPending
                && (runner == null || (runnerAppId == g.Def.AppId && g.Running));
            launch.Text = runner != null && !launchPending && (g == null || !g.Running) ? "Finishing scene…"
                : launchPending ? "Starting scene…" : g != null && g.Running ? "Restart into selected scene" : "Launch selected scene";
            if (scene == null) { details.Text = "Choose a scene."; return; }
            bool segment = scene.SegmentDurationSeconds > 0;
            options.Visible = autoClose.Visible = duration.Visible = !segment;
            autoClose.Enabled = !segment;
            duration.Enabled = !segment && autoClose.Checked;
            bool stress = scene.Kind == "BL2Stress";
            if (DateTime.UtcNow > gpuChecked) { gpuChecked = DateTime.UtcNow.AddSeconds(3); gpuAvailable = ModePlan.GpuAvailable(); }
            gpuNote.Visible = gpuAvailable;
            modeLabel.Visible = modePicker.Visible = stress && !gpuAvailable;
            if (!segment && scene.MinimumSeconds > 0 && duration.Value < scene.MinimumSeconds) duration.Value = scene.MinimumSeconds;
            details.Text = scene.Name + "\n\n" + (scene.Verified ? (stress ? "Validated automatic combat scene" : "Confirmed direct launch") : "Experimental scene / encounter state")
                + "\n\n" + scene.Description + (scene.Game == "Cryo" ? "\n\n1920 × 1080 titled window at the top left of the main display\nCPU PhysX, starts in UnhobbleX (Your mode shortcuts or Live monitor switch modes)\nKeeps running while the panel has the focus\nconfig.cfg and the added files are restored when the demo closes" : scene.Game == "ME" ? "\n\n1280 × 720 window\nIntro/menu skipped\nStarts in UnhobbleX+ with threaded CPU PhysX and stock effects\nSelect UnhobbleX Max for extra glass on punches, barges and takeoffs, held punches, and the 120° sweep\nEnable and configure UnhobbleX Max flight in Live monitor > Extra settings > Keyboard shortcuts\nYour mode shortcuts or Live monitor switch modes\nOriginal loader, private package, saves and settings restored on exit" : "\n\n1920 × 1080 window\nStartup logos skipped\nShown without foreground activation\nControl panel stays beside the game");
            if (scene.Kind == "MEFlyby") details.Text = scene.Name + "\n\n" + scene.Description + "\n\nNo input required.\n{display}";
            if (stress) details.Text += "\n\nSix automatic weapon phases with repeated grenades and enemy waves. Saves/settings are backed up and restored. Results include FPS and actual PhysX activity. Keep the game unpaused; no input is required.";
            if (scene.Game == "Metro2033" || scene.Game == "MetroLL") details.Text = scene.Name + "\n\n" + (scene.Verified ? "Confirmed direct launch" : "Experimental scene / encounter state") + "\n\n" + scene.Description
                + "\n\n1920 × 1080 window, Advanced PhysX on\nStarts in UnhobbleX (Live monitor switches modes)\nA safe-mode question after a forced close is answered No\nuser.cfg and saves (auto_save, chapter files) are restored when the game closes";
            if (scene.Game == "Mafia2") details.Text = scene.Name + "\n\n" + scene.Description + "\n\nUses your current APEX PhysX setting. Set it to Medium or High to exercise cloth and debris. Starts in UnhobbleX+; Your configured shortcuts switch modes. Adaptive cloth targets 60 FPS independently of the 240 FPS rendering cap. Settled debris reuses resting contacts with periodic support rechecks.";
            if (scene.Game == "Arkham") details.Text += "\n\nWith the updated loader installed, select UnhobbleX+ in Live monitor for the experimental adaptive cloth budget (60 FPS target). Your configured shortcuts switch modes. Enable PhysX effects to exercise cloth. Fewer iterations can soften cloth or change tearing.";
            if (stress && modePicker.SelectedIndex == 3) details.Text += "\n\nUnhobbleX+ uses the original particle budgets with optimized goo physics. Simulation detail is reported in effects.json.";
            if (!stress && scene.Game == "BL2" && scene.Kind != "BL2Benchmark") details.Text += "\n\nTemporary equipped character: Chulainn unique SMG in slot 1 for purple-liquid ground tests; corrosive/fire/shock SMGs in slots 2–4; slag launcher/Flakker/Nukem and five grenade types in inventory. Quasar is equipped: its singularity pulls nearby particles before exploding. Pandemic remains in the backpack for green-fluid tests. Shoot enemies for blood and combat effects. Ammo/grenades replenish every second; god mode enabled.\nSelect Enhanced in Live monitor for enhanced liquid and impact effects.\nOriginal saves/settings are backed up and restored. The scene runs in the UnhobbleX loader; nothing is downloaded.";
            if (runner == null && g != null && g.Running) status.Text = "Launching will restart the running game into the selected scene.";
            string displayText=displayPicker.SelectedIndex==2?(scene.Game=="MetroLL" && scene.Route!="benchmark"?"Fullscreen at desktop resolution, your own graphics settings (this scene cannot change them)":"Fullscreen at desktop resolution, highest graphics settings (anti-aliasing included), yours restored afterwards"):displayPicker.SelectedIndex==1?"1280 × 720 window, free mouse":"1920 × 1080 window, free mouse";
            details.Text=details.Text.Replace("1920 × 1080 titled window at the top left of the main display","{display}").Replace("1280 × 720 window","{display}").Replace("1920 × 1080 window","{display}").Replace("{display}",displayText);
            details.Text=details.Text.Replace("Shown without foreground activation\nControl panel stays beside the game",backgroundLaunch.Checked && displayPicker.SelectedIndex!=2?"Opens behind other windows without taking focus":"Opens in front");
            if(displayPicker.SelectedIndex==2 && scene.Game=="Mafia2")details.Text=details.Text.Replace("Uses your current APEX PhysX setting. Set it to Medium or High to exercise cloth and debris.","Fullscreen uses the highest graphics settings (anti-aliasing, 16× filtering, High shadows and detail, ambient occlusion) and APEX PhysX High; your profile is restored afterwards.");
            if(displayPicker.SelectedIndex==2)details.Text=details.Text.Replace("Shown without foreground activation\nControl panel stays beside the game","Normal fullscreen input and focus").Replace("Keeps running while the panel has the focus","Normal fullscreen input and focus");
            else if(scene.Kind!="MEFlyby")details.Text+="\n\nMouse starts free. Click inside the game to capture it; Esc or switching away releases it. Esc also reaches the game's normal menu.";
            if (gpuAvailable) details.Text = details.Text.Replace("Starts in UnhobbleX+; Your configured shortcuts switch modes. ", "").Replace("\nStarts in UnhobbleX (Live monitor switches modes)", "").Replace(" Your configured shortcuts switch modes.", "") + "\n\nNVIDIA GPU PhysX (NVIDIA Control Panel setting): the game's PhysX effects run on the graphics card. " + ModeView.GpuNoEffect;
            LayoutPage();
        }

        // The GPU note's height (layout units) for a width, wrapped as the label draws it.
        int NoteHeight(int width)
        {
            return (int)Math.Ceiling(TextRenderer.MeasureText(gpuNote.Text, gpuNote.Font, new Size(P(Math.Max(100, width)), int.MaxValue), TextFormatFlags.WordBreak | TextFormatFlags.NoPrefix).Height / scale) + 4;
        }

        void LayoutPage()
        {
            if (layingOut || closing || IsDisposed || Disposing) return;
            layingOut = true; layoutBounds = new ControlBoundsBatch();
            SuspendLayout(); content.SuspendLayout();
            try {
            int w = Math.Max(270, (int)(PanelLayout.ContentWidth(this) / scale) - 18), h = (int)(ClientSize.Height / scale);
            bool wide = w >= 780;
            Place(title, 14, 12, w - 28, 32);
            var selectedScene = scenePicker.SelectedItem as TestScene;
            bool stressScene = selectedScene != null && selectedScene.Kind == "BL2Stress";
            bool segment = selectedScene != null && selectedScene.SegmentDurationSeconds > 0;
            int y;
            // Size the scene list to its entries (scrolls beyond the cap) instead of a fixed tall box.
            int fitH = (int)Math.Ceiling(scenePicker.Items.Count * scenePicker.ItemHeight / scale) + 8;
            if (wide) {
                // Two columns: game and scene list on the left; run options, launch buttons and the scene description on the right.
                int listW = Math.Min(400, (w - 40) / 2), rx = listW + 26, rw = w - rx - 14, lw = 190, fx = rx + lw + 8, fw = Math.Max(100, rw - lw - 8);
                int ry = 56;
                Place(displayLabel, rx, ry + 4, lw, 22); Place(displayPicker, fx, ry, Math.Min(300, fw), 28); ry += 34;
                Place(backgroundLaunch, fx, ry, fw, 26); ry += 32;
                if (gpuNote.Visible) { int nh = NoteHeight(rw); Place(gpuNote, rx, ry, rw, nh); ry += nh + 8; }
                if (!segment) { Place(options, rx, ry + 3, lw, 22); Place(duration, fx, ry, 96, 26); Place(autoClose, fx + 108, ry, 120, 26); ry += 34; }
                if (stressScene && !gpuAvailable) { Place(modeLabel, rx, ry + 4, lw, 22); Place(modePicker, fx, ry, Math.Min(300, fw), 28); ry += 36; }
                ry += 6;
                Place(launch, rx, ry, Math.Min(250, rw - 96), 36); Place(refresh, rx + Math.Min(250, rw - 96) + 8, ry, 88, 36); ry += 50;
                int detailW = rw;
                int textH = (int)Math.Ceiling(TextRenderer.MeasureText(details.Text, details.Font, new Size(P(Math.Max(100, detailW - 24)), int.MaxValue), TextFormatFlags.WordBreak | TextFormatFlags.NoPrefix).Height / scale) + 28;
                int listH = Math.Max(120, Math.Min(Math.Max(380, h - 140), fitH));
                Place(gamePicker, 14, 56, listW, 28);
                Place(path, 14, 94, listW, 34);
                Place(scenePicker, 14, 140, listW, listH);
                Place(details, rx, ry, detailW, textH);
                y = Math.Max(140 + listH, ry + textH) + 18;
            } else {
                Place(gamePicker, 14, 56, Math.Min(410, w - 28), 28);
                Place(path, 14, 94, w - 28, 34);
                int narrowListH = Math.Max(90, Math.Min(200, fitH));
                Place(scenePicker, 14, 140, w - 28, narrowListH);
                int textH = (int)Math.Ceiling(TextRenderer.MeasureText(details.Text, details.Font, new Size(P(Math.Max(100, w - 28 - 24)), int.MaxValue), TextFormatFlags.WordBreak | TextFormatFlags.NoPrefix).Height / scale) + 28;
                int detailH = Math.Max(200, textH);
                int dy = 140 + narrowListH + 12;
                Place(details, 14, dy, w - 28, detailH);
                y = dy + detailH + 18;
                if (!segment) {
                    Place(options, 14, y + 4, Math.Min(228, w - 28), 22);
                    y += 28; Place(duration, 14, y, 96, 26); Place(autoClose, 122, y, 120, 26);
                    y += 40;
                }
                Place(displayLabel, 14, y, w - 28, 22); y += 24;
                Place(displayPicker, 14, y, Math.Min(360, w - 28), 28); y += 38;
                Place(backgroundLaunch, 14, y, w - 28, 26); y += 34;
                if (gpuNote.Visible) { int nh = NoteHeight(w - 28); Place(gpuNote, 14, y, w - 28, nh); y += nh + 8; }
                if (stressScene && !gpuAvailable) {
                    Place(modeLabel, 14, y + 4, Math.Min(228, w - 28), 22);
                    if (w < 560) { y += 28; Place(modePicker, 14, y, Math.Min(300, w - 28), 28); }
                    else Place(modePicker, 244, y, Math.Min(300, w - 258), 28);
                    y += 40;
                }
                Place(launch, 14, y, Math.Min(250, w - 28), 36);
                y += 44;
                Place(refresh, 14, y, 88, 36);
                y += 50;
            }
            Place(status, 14, y, w - 28, 100);
            layoutBounds.Set(content,0,AutoScrollPosition.Y,P(w),P(y+116));
            layoutBounds.Apply();
            if (AutoScrollMinSize.Height != P(y+116)) AutoScrollMinSize = new Size(0,P(y+116));
            } finally {
                layoutBounds=null;content.ResumeLayout(false);ResumeLayout(false);
                // Child-bound batching suppresses intermediate layout requests;
                // explicitly recalculate the viewport once its final extent is known.
                PerformLayout();layingOut=false;
            }
        }

        void Launch()
        {
            if (!Enabled || launchPending) return;
            var scene = scenePicker.SelectedItem as TestScene; var g = InstalledGame;
            // Revalidate only the chosen game at action time; tab navigation
            // and the runner's polling never perform a synchronous full scan.
            if(g!=null)Installer.Inspect(g);
            if (scene == null || g == null || g.Dir == null || (runner != null && (runnerAppId != g.Def.AppId || !g.Running))) return;
            try
            {
                var previous = runner;
                int previousPid = previous != null ? previous.Id : 0;
                string previousReceipt = cleanupReceipt;
                string nextReceipt = Path.Combine(Path.GetTempPath(), "UnhobbleX-scene-cleanup-" + Guid.NewGuid().ToString("N") + ".txt");
                launchPending = true;
                var outputState = new RunOutput();
                lock (logLock) { log.Length = 0; runOutput = outputState; }
                var started = SceneLauncher.Start(scene, g, autoClose.Checked ? (int)duration.Value : 0, delegate(object sender, DataReceivedEventArgs e) {
                    if (e.Data == null) { System.Threading.Interlocked.Increment(ref outputState.ClosedStreams); return; }
                    lock (logLock) {
                        if (runOutput != outputState) return; // ignore late output from a replaced launcher
                        if (e.Data == "[scene-launch-ready]") launchPending = false;
                        log.AppendLine(e.Data); if (log.Length > 24000) log.Remove(0, log.Length - 12000);
                    }
                }, gpuAvailable ? "gpu" : scene.Kind == "MEFlyby" ? "all" : (scene.Game == "ME" || scene.Game == "Mafia2") ? "enhanced" : new[] { "off", "collision", "all", "enhanced" }[modePicker.SelectedIndex], previousPid, previousReceipt, nextReceipt,
                   SceneLauncher.DisplayModes[displayPicker.SelectedIndex], backgroundLaunch.Checked);
                runner = started; if(RunStateChanged!=null)RunStateChanged(this,EventArgs.Empty); runnerAppId = g.Def.AppId; cleanupReceipt = nextReceipt;
                if (previous != null) previous.Dispose();
                status.Text = "Starting " + scene.Name + " …"; status.ForeColor = Color.DimGray;
                launch.Enabled = false; launch.Text = "Starting scene…"; poll.Start();
            }
            catch (Exception ex) { launchPending = false; status.Text = "Could not launch: " + ex.Message; status.ForeColor = Color.Firebrick; UpdateSelection(); }
        }

        void PollRun()
        {
            if (runner == null) return;
            string output; lock (logLock) output = log.ToString();
            if (output.Length > 0) status.Text = output.Substring(Math.Max(0, output.Length - 900)).Trim();
            if (!runner.HasExited) {
                if (DateTime.UtcNow >= nextScan) { nextScan = DateTime.UtcNow.AddSeconds(1); RefreshGames(); }
                return;
            }
            // An inherited stdout/stderr handle can outlive the launcher. Never
            // WaitForExit() on the UI thread: it also waits for asynchronous readers.
            // Give trailing output a bounded grace period while continuing to pump UI.
            if (runOutput != null && System.Threading.Interlocked.CompareExchange(ref runOutput.ClosedStreams, 0, 0) < 2) {
                if (runOutput.DrainDeadline == default(DateTime)) runOutput.DrainDeadline = DateTime.UtcNow.AddSeconds(1);
                if (DateTime.UtcNow < runOutput.DrainDeadline) return;
            }
            int code = runner.ExitCode; runner.Dispose(); runner = null; launchPending = false; poll.Stop();
            // The last scan may still describe the game before it exited.
            // Polling stops here, so a cached running result would leave Restart
            // on the button indefinitely. Invalidate before notifying other pages.
            GameDiscovery.Invalidate();
            if(RunStateChanged!=null)RunStateChanged(this,EventArgs.Empty);
            lock (logLock) output = log.ToString();
            status.Text = output.Length == 0 ? (code == 0 ? "Test finished. Review the run in Live monitor." : "The scene launcher failed.") : output.Substring(Math.Max(0, output.Length - 900)).Trim();
            status.ForeColor = code == 0 ? Color.FromArgb(34, 139, 80) : Color.Firebrick;
            RequestGames(true);
        }

        protected override void Dispose(bool disposing)
        {
            if (disposing) { closing=true;resizeLayout.Dispose();discovery.Dispose(); tips.Dispose(); poll.Stop(); poll.Dispose(); if (runner != null) { runner.Dispose(); runner = null; } }
            base.Dispose(disposing);
        }
    }
}
