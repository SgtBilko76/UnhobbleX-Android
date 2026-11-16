using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Text;
using System.Windows.Forms;

namespace UnhobbleX
{
    // The mini-game as end users get it: the game (on the Jolt physics engine, so it needs no PhysX runtime and no other game) and its
    // art are embedded in this panel and written to a staging folder on first play.
    static class MiniGamePackage
    {
        public const string GameResource="MiniGame.StandalonePlayground.exe";
        // Embedded resource -> path under the staging folder. The game finds its content through these relative paths.
        static readonly string[][] Files=new[]{
            new[]{GameResource,@"playground\build\StandalonePlayground.exe"},new[]{"MiniGame.Jolt.LICENSE.txt",@"licenses\Jolt.LICENSE.txt"},
            new[]{"MiniGame.rabbit.ply",@"playground\build\rabbit.ply"},new[]{"MiniGame.watergun_rig.uxw",@"playground\build\watergun_rig.uxw"},
            new[]{"UnhobbleX.Icon",@"assets\branding\unhobblex.ico"},new[]{"MiniGame.arena.uxb",@"assets\minigame\arena\arena.uxb"},
            new[]{"MiniGame.texture1.png",@"assets\minigame\arena\texture1.png"},new[]{"MiniGame.texture3.jpg",@"assets\minigame\arena\texture3.jpg"}};
        static readonly string Data=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),"UnhobbleX");
        // "minigame-independent" is the folder earlier panel versions already used for this game; it keeps being reused rather than leaving a second copy behind.
        public static readonly string StageRoot=Path.Combine(Data,"minigame-independent");
        public static string BuildDir { get { return Path.Combine(StageRoot,"playground","build"); } }
        public static string Exe { get { return Path.Combine(BuildDir,"StandalonePlayground.exe"); } }
        public static bool Embedded { get { using(var s=Assembly.GetExecutingAssembly().GetManifestResourceStream(GameResource))return s!=null; } }

        static string Hex(byte[] hash) { var text=new StringBuilder();foreach(byte b in hash)text.Append(b.ToString("X2"));return text.ToString(); }
        static string Sha256(byte[] data) { using(var h=SHA256.Create())return Hex(h.ComputeHash(data)); }
        static string Sha256(string path) { using(var f=new FileStream(path,FileMode.Open,FileAccess.Read,FileShare.ReadWrite|FileShare.Delete))using(var h=SHA256.Create())return Hex(h.ComputeHash(f)); }

        public static void Stage(){StageAt(StageRoot);}
        // Writes the game and its content under the folder given. A file that is already identical is left alone.
        internal static void StageAt(string destination)
        {
            var assembly=Assembly.GetExecutingAssembly();
            foreach(var file in Files)
            {
                byte[] data;
                using(var source=assembly.GetManifestResourceStream(file[0]))
                {
                    if(source==null)throw new IOException("This build does not include the mini-game ("+file[0]+").");
                    using(var memory=new MemoryStream()){source.CopyTo(memory);data=memory.ToArray();}
                }
                string target=Path.Combine(destination,file[1]);
                if(File.Exists(target) && new FileInfo(target).Length==data.Length && Sha256(target)==Sha256(data))continue;
                Directory.CreateDirectory(Path.GetDirectoryName(target));
                File.WriteAllBytes(target,data);
            }
        }
        // The first-person arena as the game starts by default; only the window to embed into and the thread count come from the panel.
        public static string GameArguments(long parent,int threads,bool fullscreen=false)
        {
            return "--particles 12000 --threads "+threads+" --steps 240 --warmup 120 --scene legacy --render flex --lighting studio --shooter --ammo balls"+(fullscreen?" --fullscreen":"")
                +(parent!=0?" --parent-window "+unchecked((ulong)parent).ToString(System.Globalization.CultureInfo.InvariantCulture):"");
        }
        // The last lines the game logged next to its exe, for a failure that printed nothing.
        public static string LogTail(string exeDirectory)
        {
            try {string log=Path.Combine(exeDirectory,"playground.log");if(File.Exists(log)){var lines=File.ReadAllLines(log);return string.Join(" ",lines,Math.Max(0,lines.Length-3),Math.Min(3,lines.Length)).Trim();}}
            catch(IOException){} catch(UnauthorizedAccessException){} catch(ArgumentException){}
            return "";
        }
    }

    // Hosts the game in a panel tab, or in its own window. A development checkout (playground\independent\build.bat near the exe) runs the exe
    // that script builds, so it is always the current code; otherwise the embedded copy is staged and started.
    // The mini-game's key hints. [KEY] is drawn as a keycap, like the game's own controls menu;
    // whatever does not fit is left off at a whole hint rather than cut through a keycap.
    sealed class KeyHintBar : Control
    {
        static readonly Color Cap=Color.FromArgb(29,32,37), CapEdge=Color.FromArgb(115,120,133);
        const TextFormatFlags Flags=TextFormatFlags.NoPadding|TextFormatFlags.SingleLine|TextFormatFlags.VerticalCenter|TextFormatFlags.NoPrefix;
        public KeyHintBar(){SetStyle(ControlStyles.AllPaintingInWmPaint|ControlStyles.OptimizedDoubleBuffer|ControlStyles.UserPaint|ControlStyles.ResizeRedraw,true);}
        protected override void OnTextChanged(EventArgs e){base.OnTextChanged(e);Invalidate();}
        protected override void OnPaint(PaintEventArgs e)
        {
            Graphics g=e.Graphics;g.Clear(BackColor);
            string s=Text??"";int x=Padding.Left,right=Width-Padding.Right,capH=Math.Min(Height-8,Font.Height+7),capY=(Height-capH)/2;
            for(int at=0;at<s.Length;)
            {
                int open=s.IndexOf('[',at),close=open<0?-1:s.IndexOf(']',open);if(close<0)open=-1;
                string plain=open<0?s.Substring(at):s.Substring(at,open-at);
                int plainW=plain.Length>0?TextRenderer.MeasureText(g,plain,Font,Size.Empty,Flags).Width:0;
                if(open<0){if(x+plainW<=right)TextRenderer.DrawText(g,plain,Font,new Rectangle(x,0,plainW+2,Height),ForeColor,Flags);break;}
                string key=s.Substring(open+1,close-open-1);int keyW=TextRenderer.MeasureText(g,key,Font,Size.Empty,Flags).Width,capW=Math.Max(capH,keyW+12);
                // The text after this key, up to the next one, belongs with it: both fit or neither is drawn.
                int next=s.IndexOf('[',close+1);string label=next<0?s.Substring(close+1):s.Substring(close+1,next-close-1);
                int labelW=TextRenderer.MeasureText(g,label.TrimEnd(),Font,Size.Empty,Flags).Width;
                if(x+plainW+capW+labelW>right)break;
                if(plainW>0){TextRenderer.DrawText(g,plain,Font,new Rectangle(x,0,plainW+2,Height),ForeColor,Flags);x+=plainW;}
                Rectangle r=new Rectangle(x,capY,capW,capH);
                using(SolidBrush b=new SolidBrush(Cap))g.FillRectangle(b,r);
                using(Pen p=new Pen(CapEdge))g.DrawRectangle(p,r.X,r.Y,r.Width-1,r.Height-1);
                TextRenderer.DrawText(g,key,Font,r,Theme.Bright,Flags|TextFormatFlags.HorizontalCenter);
                x+=capW+4;string shown=label.TrimEnd();
                if(shown.Length>0)TextRenderer.DrawText(g,shown,Font,new Rectangle(x,0,labelW+2,Height),ForeColor,Flags);
                x+=TextRenderer.MeasureText(g,label,Font,Size.Empty,Flags).Width;at=next<0?s.Length:next;
            }
        }
    }
    sealed class MiniGameView : UserControl
    {
        const string Intro="PHYSIX / 2014 REBUILT\r\n\r\nA first-person physics arena on the Jolt engine: dominoes, a breakable goblet, cloth, water, several ammo types and a grenade with gravity bombs.";
        const string Keys="[WASD] move  [1-6] ammo  [Wheel] strength  [RMB] pose  [I] inspect  [G] grenade  [F] fly  [Esc] mouse  [F11] full screen  [F5]/[F6] physics  [F8] overlay  [F7] details";
        static readonly Color Muted=Color.DimGray, Good=Color.FromArgb(30,130,76), Bad=Color.FromArgb(190,60,50), Accent=Color.FromArgb(46,160,90);
        readonly Panel header = new Panel(), host = new Panel();
        readonly FlowLayoutPanel bar = new FlowLayoutPanel(), threadBox = new FlowLayoutPanel();
        readonly Label title = new Label(), status = new Label(), placeholder = new Label(), threadLabel = new Label();
        readonly KeyHintBar help = new KeyHintBar();
        readonly Button play = new Button(), window = new Button(), full = new Button(), stop = new Button();
        readonly NumericUpDown threads = new NumericUpDown { Minimum=1, Maximum=32, Value=Math.Min(12,Environment.ProcessorCount), Width=55 };
        readonly Timer poll = new Timer { Interval=200 };
        readonly StringBuilder errors = new StringBuilder();
        readonly object resizeLock = new object();bool resizeBusy,resizePending,resizeShow;IntPtr resizeChild;int resizeWidth,resizeHeight;
        Process launcher; IntPtr child; string root,note,runDirectory;
        bool stopping,disposed,embeddedRun,preparing,packaged,noteIsError;
        public Action Stopped;
        public Func<bool> LaunchAllowed;
        public bool IsBusy { get { return launcher!=null || preparing; } }
        public event EventHandler BusyChanged;
        internal Panel Viewport { get { return host; } }
        internal IntPtr ChildWindow { get { return child; } }
        delegate bool EnumWindow(IntPtr handle,IntPtr parameter);
        [DllImport("user32.dll")] static extern bool EnumChildWindows(IntPtr parent,EnumWindow callback,IntPtr parameter);
        [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern int GetClassName(IntPtr window,StringBuilder name,int capacity);
        [DllImport("user32.dll")] static extern bool SetWindowPos(IntPtr window,IntPtr insertAfter,int x,int y,int w,int h,uint flags);
        [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern IntPtr GetProp(IntPtr window,string name);
        [DllImport("user32.dll")] static extern bool PostMessage(IntPtr window,uint message,IntPtr w,IntPtr l);
        [DllImport("user32.dll")] static extern bool IsWindow(IntPtr window);
        [DllImport("user32.dll")] static extern IntPtr GetForegroundWindow();
        [DllImport("user32.dll")] static extern bool ShowWindowAsync(IntPtr window,int command);

        // The checkout folder (the one holding playground\independent\build.bat) at or above a start folder, or null.
        internal static string FindRoot(string start)
        {
            try {var directory=new DirectoryInfo(start);for(int i=0;i<8 && directory!=null;i++,directory=directory.Parent)
                if(File.Exists(Path.Combine(directory.FullName,"playground","independent","build.bat")))return directory.FullName;}
            catch(IOException){} catch(ArgumentException){} catch(UnauthorizedAccessException){}
            return null;
        }
        static string ResolveRoot(){return FindRoot(Path.GetDirectoryName(typeof(MiniGameView).Assembly.Location))??FindRoot(Application.StartupPath);}

        string LocalExe { get { return root==null?null:Path.Combine(root,"playground","build","StandalonePlayground.exe"); } }
        bool LocalExists { get { return LocalExe!=null && File.Exists(LocalExe); } }
        // Whether there is a game to start at all, and if not, why.
        string Missing { get {
            if(!packaged && LocalExists)return null;
            if(MiniGamePackage.Embedded)return null;
            return root!=null?"The game is not built yet. Run playground\\independent\\build.bat, then come back to this tab.":"The mini-game is not included in this build.";
        } }
        bool Blocked { get { return LaunchAllowed!=null && !LaunchAllowed(); } }
        bool CanPlay { get { return !IsBusy && Missing==null && !Blocked; } }

        public MiniGameView()
        {
            Dock=DockStyle.Fill;BackColor=Theme.Bg;ForeColor=Theme.Bright;root=ResolveRoot();
            // A development checkout wins so the exe it builds is what runs; UNHOBBLEX_MINIGAME_EMBEDDED=1 forces the end-user path.
            packaged=MiniGamePackage.Embedded && (root==null || Environment.GetEnvironmentVariable("UNHOBBLEX_MINIGAME_EMBEDDED")=="1");

            header.Dock=DockStyle.Top;header.Height=110;header.BackColor=Color.FromArgb(244,246,249);header.ForeColor=Color.FromArgb(35,44,58);
            title.Text="Physix / 2014 Rebuilt";title.Font=new Font("Segoe UI",13,FontStyle.Bold);title.AutoSize=false;title.Padding=new Padding(11,10,0,0);
            bar.AutoSize=false;bar.WrapContents=true;bar.Padding=new Padding(14,0,14,0);
            Prepare(play,"Play in tab",118,true);Prepare(window,"Separate window",140,false);Prepare(full,"Full screen",110,false);Prepare(stop,"Close game",118,false);
            threadBox.AutoSize=true;threadBox.AutoSizeMode=AutoSizeMode.GrowAndShrink;threadBox.WrapContents=false;threadBox.Margin=new Padding(10,0,0,8);
            threads.Margin=new Padding(0,5,0,0);threadLabel.Text="CPU threads";threadLabel.AutoSize=true;threadLabel.Margin=new Padding(6,8,0,0);
            threadBox.Controls.Add(threads);threadBox.Controls.Add(threadLabel);
            bar.Controls.AddRange(new Control[]{play,window,full,stop,threadBox});
            status.AutoSize=false;status.Padding=new Padding(12,0,14,8);
            // The header is laid out by hand (LayoutHeader), so its height always follows what it holds and never keeps a stale size.
            header.Controls.Add(status);header.Controls.Add(bar);header.Controls.Add(title);

            help.Text=Keys;help.Dock=DockStyle.Bottom;help.Height=30;help.Padding=new Padding(12,0,12,0);help.Font=new Font("DejaVu Sans Mono",8);help.ForeColor=Theme.Text;
            host.Dock=DockStyle.Fill;host.BackColor=Theme.Bg;
            placeholder.Dock=DockStyle.Fill;placeholder.TextAlign=ContentAlignment.MiddleCenter;placeholder.ForeColor=Theme.Bright;placeholder.Font=new Font("DejaVu Sans Mono",10);host.Controls.Add(placeholder);
            Controls.Add(host);Controls.Add(help);Controls.Add(header);

            play.Click+=delegate {Start(true,false);};window.Click+=delegate {Start(false,false);};full.Click+=delegate {Start(false,true);};stop.Click+=delegate {Stop();};
            header.Resize+=delegate {LayoutHeader();};
            host.Resize+=delegate {ResizeGame();};poll.Tick+=delegate {Poll();};
            VisibleChanged+=delegate {if(!Visible && child!=IntPtr.Zero)PostMessage(child,0x0008,IntPtr.Zero,IntPtr.Zero);ResizeGame();if(Visible)RefreshState();};
            RefreshState();
        }
        static void Prepare(Button b,string text,int width,bool primary)
        {
            b.Text=text;b.Size=new Size(width,32);b.Margin=new Padding(0,0,8,8);b.FlatStyle=FlatStyle.Flat;b.UseMnemonic=false;b.Cursor=Cursors.Hand;
            b.FlatAppearance.BorderColor=primary?Accent:Color.FromArgb(200,208,220);b.BackColor=primary?Accent:Color.FromArgb(248,250,252);b.ForeColor=primary?Color.White:Color.FromArgb(35,44,58);
        }
        // Title, then the buttons (wrapping when the window is narrow), then the status line (wrapping when it is long); the header is as tall as the three together.
        bool laying;
        void LayoutHeader()
        {
            if(laying)return;laying=true;
            try {
                int width=header.ClientSize.Width;if(width<=0)width=Math.Max(Width,600);
                title.SetBounds(0,0,width,44);
                int barHeight=Math.Max(40,bar.GetPreferredSize(new Size(width,0)).Height);
                bar.SetBounds(0,44,width,barHeight);
                var size=TextRenderer.MeasureText(status.Text,status.Font,new Size(Math.Max(100,width-26),0),TextFormatFlags.WordBreak|TextFormatFlags.NoPrefix);
                int statusHeight=Math.Max(24,size.Height+10);
                status.SetBounds(0,44+barHeight,width,statusHeight);
                header.Height=44+barHeight+statusHeight;
            } finally {laying=false;}
        }
        void SetStatus(string text,Color color){status.Text=text;status.ForeColor=color;}

        internal void StartEmbedded() {Start(true,false);}
        void Start(bool embedded,bool fullscreen)
        {
            if(!CanPlay){RefreshState();return;}
            errors.Clear();stopping=false;child=IntPtr.Zero;embeddedRun=embedded;note=null;noteIsError=false;
            long parent=embedded?host.Handle.ToInt64():0;int count=(int)threads.Value;
            if(!packaged && LocalExists){Launch(null,LocalExe,root,parent,count,fullscreen);return;}
            preparing=true;RefreshState();OnBusyChanged();
            System.Threading.ThreadPool.QueueUserWorkItem(delegate {
                string error=null;
                try {MiniGamePackage.Stage();} catch(Exception e){error=e.Message;}
                if(disposed || !IsHandleCreated)return;
                try {BeginInvoke((MethodInvoker)delegate {Launch(error,MiniGamePackage.Exe,MiniGamePackage.StageRoot,parent,count,fullscreen);});} catch(InvalidOperationException){}});
        }
        void Launch(string error,string executable,string workingDirectory,long parent,int count,bool fullscreen)
        {
            preparing=false;
            if(error==null && !stopping)
            {
                try {
                    var info=new ProcessStartInfo(executable,MiniGamePackage.GameArguments(parent,count,fullscreen)) {
                        UseShellExecute=false,CreateNoWindow=true,WorkingDirectory=workingDirectory,RedirectStandardError=true,RedirectStandardOutput=true};
                    launcher=new Process {StartInfo=info};runDirectory=Path.GetDirectoryName(executable);
                    launcher.ErrorDataReceived+=delegate(object sender,DataReceivedEventArgs e){if(e.Data!=null)lock(errors){if(errors.Length>6000)errors.Clear();errors.AppendLine(e.Data);}};
                    launcher.OutputDataReceived+=delegate(object sender,DataReceivedEventArgs e){};
                    launcher.Start();launcher.BeginErrorReadLine();launcher.BeginOutputReadLine();poll.Start();
                    RefreshState();OnBusyChanged();return;
                } catch(Exception e){error=e.Message;if(launcher!=null)launcher.Dispose();launcher=null;}
            }
            Finished(error!=null?"Could not start: "+error:"Closed before it started.",error!=null);
        }
        // The game is gone (or never started): back to the idle state, saying how it ended.
        void Finished(string text,bool isError)
        {
            stopping=false;preparing=false;child=IntPtr.Zero;note=text;noteIsError=isError;poll.Stop();
            RefreshState();OnBusyChanged();
            var next=Stopped;Stopped=null;if(next!=null)next();
        }
        void OnBusyChanged(){if(BusyChanged!=null)BusyChanged(this,EventArgs.Empty);}

        // Everything the tab shows follows from the state: nothing is set anywhere else except the viewport while the game is embedded and running.
        public void RefreshState()
        {
            bool busy=IsBusy,playing=child!=IntPtr.Zero;string missing=Missing;
            // Idle: the two play buttons. Busy: only Close game, which is disabled while the game is already closing.
            play.Visible=window.Visible=full.Visible=!busy;stop.Visible=busy;
            play.Enabled=window.Enabled=full.Enabled=CanPlay;stop.Enabled=busy && !stopping;threads.Enabled=!busy;help.Visible=missing==null;
            string text,hint=null;Color color=Muted;
            if(stopping){text="Closing the game...";hint="Closing the mini-game...";}
            else if(preparing){text="Preparing the game...";hint="Preparing the mini-game...";}
            else if(busy && !playing){text="Starting the game...";hint="Loading the mini-game...";}
            else if(playing){
                text=embeddedRun?"Playing in this tab. Click Resume in the game; Esc releases the mouse; F11 toggles full screen.":"Playing in a separate window. F11 toggles full screen; Close game ends it.";color=Good;
                if(!embeddedRun)hint="The game is running in its own window.\r\nUse Close game here, or close that window.";
            }
            else if(missing!=null){text=missing;hint=Intro+"\r\n\r\n"+missing;}
            else if(Blocked){text="Waiting for the current install, test scene or benchmark to finish.";hint=Intro+"\r\n\r\nThe game can start when that is done.";}
            else if(note!=null){text=note;color=noteIsError?Bad:Muted;hint=Intro+"\r\n\r\nChoose Play in tab to start a fresh arena.";}
            else {text="Ready.";hint=Intro+"\r\n\r\nChoose Play in tab to begin.";}
            SetStatus(text,color);LayoutHeader();
            // While the game is embedded and showing, the viewport (ResizeGame) decides whether the placeholder covers it.
            if(hint!=null){placeholder.Text=hint;placeholder.Visible=true;}
            else if(!playing || !embeddedRun)placeholder.Visible=true;
            else ResizeGame();
        }
        // A tab game in full screen (F11) is a window of its own until F11 docks it back; its size is not the tab's then.
        bool GameFullscreen { get { return child!=IntPtr.Zero && GetProp(child,"UnhobbleXPlaygroundFullscreen")!=IntPtr.Zero; } }
        protected override bool ProcessCmdKey(ref Message msg,System.Windows.Forms.Keys keyData)
        {
            // F11 pressed while the panel, not the game, has the keyboard still toggles the tab game's full screen.
            if(keyData==System.Windows.Forms.Keys.F11 && embeddedRun && child!=IntPtr.Zero && IsWindow(child)){PostMessage(child,0x0100,(IntPtr)0x7A,IntPtr.Zero);return true;}
            return base.ProcessCmdKey(ref msg,keyData);
        }
        void ResizeGame(){if(embeddedRun && child!=IntPtr.Zero && IsWindow(child) && !GameFullscreen){
            int w=Math.Max(1,host.ClientSize.Width),h=Math.Max(1,host.ClientSize.Height);bool fits=w>=760 && h>=430;
            placeholder.Visible=!fits;placeholder.Text=fits?"":"Enlarge the panel to continue playing.\r\nThe game is paused; Resume returns mouse control.";
            lock(resizeLock){resizeChild=child;resizeWidth=w;resizeHeight=h;resizeShow=fits && Visible;resizePending=true;if(resizeBusy)return;resizeBusy=true;}
            System.Threading.ThreadPool.QueueUserWorkItem(delegate {for(;;){IntPtr target;int rw,rh;bool show;
                lock(resizeLock){if(!resizePending){resizeBusy=false;return;}target=resizeChild;rw=resizeWidth;rh=resizeHeight;show=resizeShow;resizePending=false;}
                if(IsWindow(target)){SetWindowPos(target,IntPtr.Zero,0,0,rw,rh,0x4000|0x0004|0x0010);ShowWindowAsync(target,show?4:0);}}});}}
        void Poll()
        {
            if(launcher==null)return;
            if(launcher.HasExited)
            {
                int code=launcher.ExitCode;bool wasStopping=stopping;launcher.Dispose();launcher=null;
                string error;lock(errors)error=errors.ToString().Trim();if(error.Length==0 && code!=0)error=MiniGamePackage.LogTail(runDirectory);
                if(code==0 || wasStopping)Finished("Game closed. Choose Play to start again.",false);
                else Finished("The game stopped unexpectedly"+(error.Length>0?": "+error:" (exit code "+code+")."),true);
                return;
            }
            bool had=child!=IntPtr.Zero;
            if(child==IntPtr.Zero && embeddedRun){EnumWindow find=delegate(IntPtr h,IntPtr unused){var name=new StringBuilder(128);GetClassName(h,name,128);if(name.ToString()=="UnhobbleXPlayground"){
                if(stopping)PostMessage(h,0x0010,IntPtr.Zero,IntPtr.Zero);if(GetProp(h,"UnhobbleXPlaygroundReady")!=IntPtr.Zero){child=h;return false;}}return true;};EnumChildWindows(host.Handle,find,IntPtr.Zero);}
            if(child==IntPtr.Zero && !embeddedRun){try{launcher.Refresh();child=launcher.MainWindowHandle;}catch(InvalidOperationException){}}
            if(stopping && child!=IntPtr.Zero)PostMessage(child,0x0010,IntPtr.Zero,IntPtr.Zero);
            if(!had && child!=IntPtr.Zero){RefreshState();ResizeGame();}
        }
        public void Stop(){if(!IsBusy || stopping)return;stopping=true;if(child!=IntPtr.Zero)PostMessage(child,0x0010,IntPtr.Zero,IntPtr.Zero);RefreshState();}
        internal static bool RoutesToGame(int action,IntPtr active,IntPtr game,IntPtr form,bool visible){return action>=0 && action<4 && game!=IntPtr.Zero && (active==game || (form!=IntPtr.Zero && active==form && visible));}
        internal bool TryShortcut(int action){if(action<0 || action>3)return false;var form=FindForm();IntPtr active=GetForegroundWindow();
            if(child==IntPtr.Zero || !IsWindow(child))return IsBusy && embeddedRun && form!=null && active==form.Handle && Visible;
            if(!RoutesToGame(action,active,child,form==null?IntPtr.Zero:form.Handle,Visible))return false;
            return PostMessage(child,0x8000+32,new IntPtr(action),IntPtr.Zero);}
        protected override void Dispose(bool disposing){if(disposing && !disposed){disposed=true;poll.Stop();poll.Dispose();if(child!=IntPtr.Zero)PostMessage(child,0x0010,IntPtr.Zero,IntPtr.Zero);if(launcher!=null)launcher.Dispose();}base.Dispose(disposing);}
    }
    partial class MainForm
    {
        readonly TabPage miniGamePage=new TabPage("Mini-game");MiniGameView miniGameView;
        void EnsureMiniGame()
        {
            if(miniGameView!=null)return;miniGameView=new MiniGameView();miniGamePage.Controls.Add(miniGameView);
            miniGameView.LaunchAllowed=delegate {return (gamesView==null || !gamesView.IsBusy) && (scenesView==null || !scenesView.IsBusy) && (benchmarksView==null || !benchmarksView.IsBusy);};
            miniGameView.BusyChanged+=delegate {UpdateLaunchAvailability();};
            FormClosing+=delegate(object sender,FormClosingEventArgs e){if(miniGameView.IsBusy && e.CloseReason==CloseReason.UserClosing){e.Cancel=true;miniGameView.Stopped=delegate {if(!IsDisposed)BeginInvoke((MethodInvoker)Close);};miniGameView.Stop();}};
        }
        public void ShowMiniGame(){EnsureMiniGame();pages.SelectedTab=miniGamePage;}
    }
}
