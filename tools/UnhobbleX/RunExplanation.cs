// What went wrong with a saved benchmark run, in plain words: the [?] in the Benchmarks tab's Saved runs list (Benchmarks.cs) opens it.
// Built from the run's record (run.json: status, counters, the error lines in its note) and its launcher.log, which is read when the
// explanation opens, so runs saved by older panels that only kept a generic note still get the scene's own reason.
using System;
using System.Collections.Generic;
using System.Drawing;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Text.RegularExpressions;
using System.Windows.Forms;

namespace UnhobbleX
{
    sealed class RunExplanation
    {
        public string Title;
        public readonly List<string> Happened = new List<string>(), Why = new List<string>(), Todo = new List<string>(), Log = new List<string>();

        public static bool HasProblem(BenchmarkRun r) { return r != null && !string.IsNullOrEmpty(r.Status) && r.Status != "Recorded"; }

        static string Sec(double s) { return s.ToString(s < 10 ? "0.0" : "0", CultureInfo.CurrentCulture) + " s"; }
        static string Num(double v) { return v.ToString("0.0", CultureInfo.CurrentCulture); }
        // A number the game wrote (always with a dot), shown like the panel's own numbers.
        static string GameNumber(string text) { double v; return double.TryParse(text.Replace(',', '.'), NumberStyles.Float, CultureInfo.InvariantCulture, out v) ? Num(v) : text; }

        static string ReadLog(string folder)
        {
            try {
                string path = folder == null ? null : Path.Combine(folder, "launcher.log");
                if (path == null || !File.Exists(path)) return "";
                var info = new FileInfo(path);
                if (info.Length <= 2 * 1024 * 1024) return File.ReadAllText(path);
                using (var stream = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.ReadWrite)) {   // only the end of a very long log
                    stream.Seek(-2 * 1024 * 1024, SeekOrigin.End);
                    using (var reader = new StreamReader(stream)) return reader.ReadToEnd();
                }
            } catch (Exception) { return ""; }
        }

        public static RunExplanation For(BenchmarkRun r, string folder)
        {
            var x = new RunExplanation();
            string note = r.Note ?? "", log = ReadLog(folder);
            bool gpu = r.PhysXProcessor == "GPU" || r.RequestedMode == "gpu";
            bool take = note.Contains("replay") || log.Contains("replay window") || log.Contains("replay-window");
            Match replayFailed = Regex.Match(log, @"replay failed: ([^\r\n]+)");
            string replayReason = replayFailed.Success ? replayFailed.Groups[1].Value.Trim() : null;
            if (replayReason == null) { var m = Regex.Match(note, @"(?:replay|take) failed\. ([^\r\n]+)"); if (m.Success) replayReason = m.Groups[1].Value.Trim(); }
            bool gameExited = Regex.IsMatch(log, @"The game exited|exited \(code|The demo exited");
            var gameAverage = Regex.Match(log, @"Average framerate: ([\d.,]+)");
            bool explained = false;

            if (r.Status == "Stopped early" || (r.StoppedEarly && r.Status != "Failed / partial"))
            {
                x.Title = "Stopped before the end";
                x.Happened.Add("Stop was pressed after about " + Sec(r.ElapsedSeconds) + ". The " + r.Frames.ToString("N0") + " frames recorded up to then are saved.");
                x.Why.Add("A stopped run is shorter than a full one and can miss the heaviest part of the scene, so its averages can differ from a complete run's.");
                x.Todo.Add("Compare it only with runs stopped at about the same point, or run the benchmark again and let it finish.");
                explained = true;
            }
            else if (r.Status == "Incomplete data")
            {
                x.Title = "Recorded, but some data is missing";
                x.Happened.Add("The run finished and was scored from " + r.Frames.ToString("N0") + " frames, but part of the data is missing or unusable.");
                if (r.Restarts > 0) x.Why.Add("The game's frame counter started over " + (r.Restarts == 1 ? "once" : r.Restarts + " times") + " while recording. That happens when the game restarts or reconnects, "
                    + "for example when the game exits and Steam starts it again, or the game reloads its graphics. Frames from before and after are both in the result.");
                if (r.LostFrames > 0) x.Why.Add(r.LostFrames.ToString("N0") + " frame" + (r.LostFrames == 1 ? " was" : "s were") + " skipped. Usually they came faster than the panel could read them (it can catch up on "
                    + Off.FramesN.ToString("N0") + " frames at a time), for example while Windows or the panel was busy." + (take ? " For a recorded take this also counts a difference between the frames the take counted and the frames the panel received." : ""));
                if (r.InvalidFrames > 0) x.Why.Add(r.InvalidFrames.ToString("N0") + " frame" + (r.InvalidFrames == 1 ? " had" : "s had") + " an unusable frame time (zero or broken) and " + (r.InvalidFrames == 1 ? "was" : "were") + " left out.");
                if (x.Why.Count == 0) x.Why.Add("The run's record marks some data as missing.");
                if (r.LostFrames + r.InvalidFrames > 0) x.Todo.Add("If the left-out frames are few next to the " + r.Frames.ToString("N0") + " recorded ones, the averages are still a good guide.");
                if (r.Restarts > 0) x.Todo.Add("Look at the frame-time chart for a gap or jump where the game restarted. If the run looks even on both sides, its averages are still a good guide.");
                x.Todo.Add("For a clean result, run it again and leave the game alone while it records.");
                explained = true;
            }

            if (!explained && replayReason != null && Regex.IsMatch(replayReason, @"\bfocus\b|\bin front\b|to the front"))
            {
                x.Title = "The game wasn't kept in front";
                x.Happened.Add("The take stopped: “" + replayReason + "”");
                x.Why.Add("In fullscreen, Metro: Last Light only plays properly as the active window. Behind another program it flickers and slows to about 15 FPS, "
                    + "so the take waits until the game is in front and stops if another program takes the focus. Windows also won't let a starting game take the focus "
                    + "while you're using another window, so a click elsewhere during the launch is enough to keep it behind.");
                x.Todo.Add("Run it again, then leave the game alone until it closes. Don't click other windows while it starts (about 10 seconds).");
                x.Todo.Add("If the game's taskbar button flashes, click it: the take starts once the game is in front.");
                explained = true;
            }
            else if (!explained && replayReason != null)
            {
                x.Title = "The recorded take didn't play out as recorded";
                x.Happened.Add("A recorded take checks that each scripted action has its effect. This one stopped at a check: “" + replayReason + "”");
                x.Why.Add("Physics differs a little from run to run, so now and then a shot, crash or throw lands differently. When a check fails, the scene didn't play the same way as in other runs, "
                    + "so its frame times wouldn't be comparable. The run is kept for reference but has no score" + (r.Frames == 0 ? ", and no frame times were kept: only frames inside a completed take count." : "."));
                x.Todo.Add("Run it again. A single failure is usually chance.");
                x.Todo.Add("If it fails every time with the same message, the take no longer matches how the scene plays on this PC (after a game update, or in this mode), and needs recording again.");
                explained = true;
            }
            else if (!explained && note.Contains("did not report a completed replay window"))
            {
                x.Title = "The recorded take didn't finish";
                x.Happened.Add("The scripted take never reached its end, so there was no complete stretch to score.");
                x.Why.Add(gameExited ? "The game closed before the take was over." : "The take stopped early. The usual causes are the game closing, or the game window losing focus so the game stopped drawing.");
                x.Todo.Add("Run it again and keep the game window in front until it closes by itself.");
                explained = true;
            }

            if (!explained && r.Status == "No frame data")
            {
                x.Title = "No frames were recorded";
                x.Happened.Add("The run ended without any frame timings, so there is nothing to score.");
                if (gameExited && r.Frames == 0)
                    x.Why.Add("The game closed about " + Sec(r.ElapsedSeconds) + " after the run started, counting the launch. "
                        + (r.WarmupSeconds > 0 ? "Recording only begins " + r.WarmupSeconds + " s after the game's first frame (the warm-up), so it closed before recording began." : "That was before recording began.")
                        + " If you didn't close it, it most likely crashed or failed to load the scene.");
                else
                    x.Why.Add("No frames reached the panel. Either UnhobbleX isn't set up in this game (the Games tab shows it), or its frame hook doesn't work with the way this game draws.");
                x.Todo.Add("Run it again.");
                x.Todo.Add("If it happens again, start the game with Play on the Games tab and check that it runs normally, and that the Games tab shows UnhobbleX as set up for it.");
                explained = true;
            }

            if (!explained && note.Contains("did not reach the end of the capture window"))
            {
                bool auto = r.AutoDetect && !r.Detected, builtIn = r.SceneId == "benchmark";
                x.Title = builtIn ? "The game closed before its benchmark finished" : "The game ended before the recording window did";
                x.Happened.Add("Recording used a fixed window: " + r.WarmupSeconds + " s of warm-up after the first frame, then up to " + r.SegmentSeconds + " s. The game closed after " + Sec(r.Seconds) + " of recorded frames, before that window was over.");
                // A built-in benchmark that runs to its end counts as complete however long the window is, so here the game closed some other way.
                if (builtIn) x.Why.Add("A built-in benchmark that runs to its end counts as a complete run even when it ends before the window does. "
                    + "This time UnhobbleX saw no sign that the benchmark finished before the game closed. If you didn't close the game, it most likely crashed or stopped partway.");
                else if (auto) x.Why.Add("Automatic start and end detection was on but didn't find the game's PhysX work"
                    + (gpu ? ". With NVIDIA GPU PhysX the physics runs on the graphics card, out of UnhobbleX's sight, so there is nothing to detect" : "")
                    + ". The panel then falls back to the fixed window, which is longer than this scene.");
                else x.Why.Add("The window was set longer than this scene runs.");
                if (r.Frames > 0) x.Why.Add("The " + r.Frames.ToString("N0") + " frames up to that point are saved (average " + Num(r.AverageFps) + " FPS"
                    + (gameAverage.Success ? "; the game's own result was " + GameNumber(gameAverage.Groups[1].Value) + " FPS" : "") + "), but the run is marked as failed because " + (builtIn ? "the benchmark didn't finish." : "it is shorter than planned."));
                if (builtIn)
                {
                    x.Todo.Add("Run it again and leave the game alone until it closes by itself.");
                    x.Todo.Add("If it closes early again, start the game with Play on the Games tab and check that it runs normally.");
                }
                else if (auto && gpu) x.Todo.Add("For GPU PhysX, turn off “Find the benchmark's start and end automatically” and set “Recorded window” shorter than the scene. This run recorded " + Sec(r.Seconds) + ".");
                else x.Todo.Add("Set “" + (r.AutoDetect ? "Longest benchmark to record" : "Recorded window") + "” shorter than the scene. This run recorded " + Sec(r.Seconds) + ".");
                explained = true;
            }

            if (!explained)
            {
                var frameStop = Regex.Match(note, @"Frame capture stopped: ([^\r\n]+)");
                string mismatch = r.ProcessorMismatch();
                if (frameStop.Success)
                {
                    x.Title = "Recording stopped partway";
                    x.Happened.Add("The panel lost the game's frame data while recording: “" + frameStop.Groups[1].Value.Trim() + "”");
                    x.Why.Add("This happens when the game closes or restarts unexpectedly, or its frame data can no longer be read.");
                    x.Todo.Add("Run it again. If it repeats, check that the game runs normally when started with Play.");
                }
                else if (note.Contains("Could not verify UnhobbleX+ was active"))
                {
                    x.Title = "UnhobbleX+ wasn't confirmed for every frame";
                    x.Happened.Add("This run asked for UnhobbleX+, but some recorded frames didn't confirm that UnhobbleX+ was on.");
                    x.Why.Add("The mode was probably still switching, or was changed during the run, so the result might mix modes.");
                    x.Todo.Add("Run it again without switching modes while it records (F5 / F6 or the Live monitor).");
                }
                else if (note.Contains("recorded PhysX mode differed"))
                {
                    x.Title = "A different PhysX mode was recorded";
                    x.Happened.Add("Some frames were drawn in a different PhysX mode than the run asked for.");
                    x.Why.Add("The mode was switched during the run (F5 / F6 or the Live monitor), or the game started in another mode. Mixed results can't be compared with other runs.");
                    x.Todo.Add("Run it again without switching modes while it records.");
                }
                else if (mismatch != null && note.Contains(mismatch))
                {
                    x.Title = gpu && r.PhysXProcessor != "GPU" ? "GPU PhysX was asked for, but the CPU ran it" : "The GPU ran PhysX instead of the CPU";
                    x.Happened.Add(mismatch);
                    x.Why.Add("NVIDIA Control Panel decides whether a game's PhysX runs on the graphics card or the processor; UnhobbleX can only speed up the processor path.");
                    x.Todo.Add("Open NVIDIA Control Panel, choose “Configure Surround, PhysX”, set the PhysX processor, then run the benchmark again.");
                }
                else if (note.Contains("did not confirm settings restoration"))
                {
                    x.Title = "Settings restore wasn't confirmed";
                    x.Happened.Add("The scene changes some game settings while it runs and puts them back afterwards. This time, putting them back wasn't confirmed.");
                    x.Why.Add("The game might still have the scene's temporary settings, for example its resolution or graphics options.");
                    x.Todo.Add("Check the game's settings. The run's launcher.log names a recovery command for this scene (shown below when it has one).");
                    foreach (Match m in Regex.Matches(log, @"[^\r\n]*(?:[Rr]ecovery|RestoreOnly|restore by hand)[^\r\n]*")) x.Log.Add(m.Value.Trim());
                }
                else if (r.LauncherExitCode != 0)
                {
                    x.Title = "The scene couldn't finish";
                    x.Happened.Add("The scene launcher, which sets up the game, runs the scene and restores your settings afterwards, reported an error (code " + r.LauncherExitCode + ").");
                    x.Why.Add("Its own words are below, from the run's launcher.log.");
                    x.Todo.Add("Run it again. If it repeats, the lines below say what to fix, and the run's folder has the full log.");
                }
                else
                {
                    x.Title = r.Status;
                    var lines = note.Split('\n').Select(l => l.Trim()).Where(l => l.Length > 0).ToList();
                    x.Happened.Add(lines.Count > 0 ? "The run reported: “" + lines[lines.Count - 1] + "”" : "The run has no further details.");
                    x.Todo.Add("Run it again. The run's folder has its full log (launcher.log).");
                }
            }

            // The launcher's own words: failures and errors, plus the game's own result when the scene printed one.
            if (log.Length > 0 && r.Status != "Incomplete data" && r.Status != "Stopped early")
            {
                var seen = new HashSet<string>(x.Log);
                foreach (var line in log.Split('\n').Select(l => l.Trim()))
                    if (line.Length > 0 && Regex.IsMatch(line, @"fail|error|could not|couldn't|exception|crash|refus|timed out|Average framerate", RegexOptions.IgnoreCase)
                        && !Regex.IsMatch(line, @"^Recovery if interrupted|^Backup:", RegexOptions.IgnoreCase) && seen.Add(line)) x.Log.Add(line);
                if (x.Log.Count > 10) x.Log.RemoveRange(0, x.Log.Count - 10);
            }
            return x;
        }
    }

    // The popup: what happened, why, what to do, and the log lines it is based on.
    static class RunExplanationDialog
    {
        public static void Show(IWin32Window owner, RunExplanation x, string folder) { using (var form = Build(x, folder)) form.ShowDialog(owner); }

        // Laid out in real pixels: fonts already render at the screen's DPI, so sizes and margins are scaled by the same factor here
        // (the form does no automatic scaling of its own).
        internal static Form Build(RunExplanation x, string folder)
        {
            float k = 1f; try { using (var g = Graphics.FromHwnd(IntPtr.Zero)) k = g.DpiX / 96f; } catch (Exception) { }
            Func<int, int> P = delegate(int n) { return (int)Math.Round(n * k); };
            Func<int, int, int, int, Padding> Pad = delegate(int l, int t, int r, int b) { return new Padding(P(l), P(t), P(r), P(b)); };
            int width = P(500);
            var form = new Form { Text = "What happened in this run", FormBorderStyle = FormBorderStyle.FixedDialog, MaximizeBox = false, MinimizeBox = false, ShowInTaskbar = false,
                StartPosition = FormStartPosition.CenterParent, AutoScaleMode = AutoScaleMode.None, Font = new Font("Segoe UI", 9f), BackColor = Color.White };
            var body = new FlowLayoutPanel { FlowDirection = FlowDirection.TopDown, WrapContents = false, AutoSize = true, AutoSizeMode = AutoSizeMode.GrowAndShrink, Padding = Pad(18, 14, 18, 6) };
            Func<string, Font, Color, Padding, Label> add = delegate(string text, Font font, Color color, Padding margin) {
                var label = new Label { Text = text, Font = font, ForeColor = color, AutoSize = true, MaximumSize = new Size(width, 0), Margin = margin, UseMnemonic = false };
                body.Controls.Add(label); return label;
            };
            var heading = new Font("Segoe UI", 9f, FontStyle.Bold);
            add(x.Title, new Font("Segoe UI", 12f, FontStyle.Bold), Color.FromArgb(30, 36, 46), Pad(0, 0, 0, 10));
            Action<string, List<string>, bool> section = delegate(string title, List<string> lines, bool bullets) {
                if (lines.Count == 0) return;
                add(title, heading, Color.FromArgb(30, 36, 46), Pad(0, 4, 0, 3));
                foreach (var line in lines) add((bullets && lines.Count > 1 ? "• " : "") + line, form.Font, Color.FromArgb(40, 46, 56), Pad(0, 0, 0, 5));
            };
            section("What happened", x.Happened, false);
            section("Why", x.Why, true);
            section("What you can do", x.Todo, true);
            if (x.Log.Count > 0) {
                add("From the run's log (launcher.log)", heading, Color.FromArgb(30, 36, 46), Pad(0, 6, 0, 3));
                add(string.Join("\n", x.Log.ToArray()), new Font("Consolas", 8.25f), Color.DimGray, Pad(0, 0, 0, 5));
            }
            var scroller = new Panel { AutoScroll = true, Dock = DockStyle.Fill };
            scroller.Controls.Add(body);
            var buttons = new FlowLayoutPanel { FlowDirection = FlowDirection.RightToLeft, Dock = DockStyle.Bottom, AutoSize = true, AutoSizeMode = AutoSizeMode.GrowAndShrink, Padding = Pad(12, 8, 12, 12), BackColor = Color.FromArgb(244, 246, 249) };
            var close = new Button { Text = "Close", DialogResult = DialogResult.Cancel, AutoSize = true, MinimumSize = new Size(P(96), P(30)), Margin = Pad(8, 0, 0, 0) };
            buttons.Controls.Add(close); form.CancelButton = close; form.AcceptButton = close;
            if (folder != null && Directory.Exists(folder)) {
                var open = new Button { Text = "Open run folder", AutoSize = true, MinimumSize = new Size(P(120), P(30)), Margin = Pad(8, 0, 0, 0) };
                open.Click += delegate { try { System.Diagnostics.Process.Start("explorer.exe", "\"" + folder + "\""); } catch (Exception) { } };
                buttons.Controls.Add(open);
            }
            form.Controls.Add(scroller); form.Controls.Add(buttons);
            // Fit the text, up to two thirds of the screen; longer explanations scroll.
            var size = body.GetPreferredSize(Size.Empty);
            int maxHeight = Math.Max(P(240), Screen.PrimaryScreen.WorkingArea.Height * 2 / 3);
            form.ClientSize = new Size(Math.Max(size.Width, width + P(36)) + (size.Height > maxHeight ? SystemInformation.VerticalScrollBarWidth : 0),
                Math.Min(size.Height, maxHeight) + buttons.GetPreferredSize(Size.Empty).Height);
            form.ActiveControl = close;
            return form;
        }
    }
}
