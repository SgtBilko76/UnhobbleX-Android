using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Text;
using System.Web.Script.Serialization;

namespace UnhobbleX
{
    static class WallClock
    {
        [DllImport("kernel32.dll")] static extern void GetSystemTimePreciseAsFileTime(out long fileTime);
        // UTC milliseconds since 1970, sub-millisecond resolution: the clock ffmpeg stamps captured frames with.
        public static double UnixMs(){long t;GetSystemTimePreciseAsFileTime(out t);return (t-116444736000000000L)/10000.0;}
    }
    sealed class VideoSegment {public string File,Encoder;public int X,Y,Width,Height;public double StartedUnixMs,StoppedUnixMs;}
    // Records the game window to capture.mkv while a benchmark runs, for side-by-side clips (tools/make_comparison_video.py).
    // Desktop Duplication and a GPU encoder keep the capture off the CPU the PhysX work runs on; the window is made topmost so
    // nothing covers it. Frame timestamps are UTC wall-clock seconds, the clock of run.json's ClockZeroUnixMs. A window that
    // moves or changes size ends the segment and starts capture-2.mkv (and so on).
    sealed class BenchmarkVideo : IDisposable
    {
        delegate bool EnumProc(IntPtr h,IntPtr l);
        [DllImport("user32.dll")] static extern bool EnumWindows(EnumProc cb,IntPtr l);
        [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr h,out uint pid);
        [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr h);
        [DllImport("user32.dll")] static extern bool IsIconic(IntPtr h);
        [DllImport("user32.dll")] static extern bool IsWindow(IntPtr h);
        [DllImport("user32.dll")] static extern bool GetClientRect(IntPtr h,out RECT r);
        [DllImport("user32.dll")] static extern bool ClientToScreen(IntPtr h,ref POINT p);
        [DllImport("user32.dll")] static extern int GetSystemMetrics(int index);
        [DllImport("user32.dll")] static extern bool SetWindowPos(IntPtr h,IntPtr after,int x,int y,int cx,int cy,uint flags);
        [DllImport("user32.dll")] static extern IntPtr SetThreadDpiAwarenessContext(IntPtr context);
        struct RECT {public int Left,Top,Right,Bottom;} struct POINT {public int X,Y;}
        static readonly string[][] Encoders={
            new[]{"h264_nvenc","-c:v h264_nvenc -preset p5 -tune hq -rc vbr -cq 17 -b:v 0"},
            new[]{"h264_amf","-c:v h264_amf -quality quality -rc cqp -qp_i 17 -qp_p 19"},
            new[]{"libx264","-vf hwdownload,format=bgra -c:v libx264 -preset ultrafast -crf 18"}};
        public static string Ffmpeg
        {
            get{
                var paths=new List<string>();string env=Environment.GetEnvironmentVariable("FFMPEG");if(!string.IsNullOrEmpty(env))paths.Add(env);
                foreach(var d in (Environment.GetEnvironmentVariable("PATH")??"").Split(';'))if(d.Trim().Length>0)try{paths.Add(Path.Combine(d.Trim().Trim('"'),"ffmpeg.exe"));}catch{}
                paths.Add(@"C:\ffmpeg\bin\ffmpeg.exe");
                return paths.FirstOrDefault(p=>{try{return File.Exists(p);}catch{return false;}});
            }
        }
        public readonly List<VideoSegment> Segments=new List<VideoSegment>();
        public string Note;
        public double BenchStart,BenchEnd;   // UTC wall-clock ms of the benchmark found from PhysX activity (0 when not found)
        readonly string folder,ffmpegPath=Ffmpeg;Process ffmpeg;IntPtr window;int[] rect,candidate;DateTime candidateSince;bool failed;
        public BenchmarkVideo(string runFolder){folder=runFolder;if(ffmpegPath==null){failed=true;Note="Video was not recorded: ffmpeg was not found (put it in PATH or its path in FFMPEG).";}}
        // About once a second with the game's process id (0 once it has gone). Capture starts when its window has kept one size for 1.5 s.
        public void Poll(int pid)
        {
            if(failed)return;
            if(pid==0){Stop();return;}
            IntPtr h;int[] r=GameRect(pid,out h);
            if(ffmpeg!=null){
                if(ffmpeg.HasExited){Note="The video encoder stopped early (exit code "+ffmpeg.ExitCode+").";Stop();failed=true;return;}
                if(h==window && r!=null && r.SequenceEqual(rect))return;
                Stop();
            }
            if(r==null){candidate=null;return;}
            if(candidate==null || !r.SequenceEqual(candidate)){candidate=r;candidateSince=DateTime.UtcNow;return;}
            if((DateTime.UtcNow-candidateSince).TotalSeconds<1.5)return;
            if(Segments.Count>=8){failed=true;Note="Video stopped after 8 segments: the game window kept moving or changing size.";return;}
            Start(h,r);
        }
        // Every poll (100 ms): a closed or minimised game window would leave whatever is behind it in the picture. A window that
        // only moved (Cryostasis: borderless at 0,0, then titled) is followed at once; one that changed size waits for Poll.
        public void Check()
        {
            if(ffmpeg==null)return;
            if(!IsWindow(window) || IsIconic(window)){Stop();return;}
            bool onMain;int[] now=ClientRect(window,out onMain);
            if(now==null || now.SequenceEqual(rect))return;
            IntPtr h=window;int[] was=rect;Stop();
            if(now[2]==was[2] && now[3]==was[3] && onMain && Segments.Count<8)Start(h,now);
        }
        static int[] ClientRect(IntPtr h,out bool onMain)
        {
            IntPtr old=IntPtr.Zero;try{old=SetThreadDpiAwarenessContext((IntPtr)(-4));}catch(EntryPointNotFoundException){}
            try{onMain=false;RECT c;var o=new POINT();if(!GetClientRect(h,out c) || !ClientToScreen(h,ref o))return null;var r=new[]{o.X,o.Y,c.Right-c.Left,c.Bottom-c.Top};onMain=OnMainDisplay(r);return r;}
            finally{if(old!=IntPtr.Zero)SetThreadDpiAwarenessContext(old);}
        }
        static bool OnMainDisplay(int[] r){   // physical pixels: call with the thread DPI aware (ClientRect, GameRect)
            return r[0]>=0 && r[1]>=0 && r[0]+r[2]<=GetSystemMetrics(0) && r[1]+r[3]<=GetSystemMetrics(1);}
        int[] GameRect(int pid,out IntPtr best)
        {
            // Physical pixels, the coordinates Desktop Duplication uses, whatever the display scaling.
            IntPtr old=IntPtr.Zero;try{old=SetThreadDpiAwarenessContext((IntPtr)(-4));}catch(EntryPointNotFoundException){}
            try{
                IntPtr found=IntPtr.Zero;int[] result=null;long area=0;
                EnumWindows(delegate(IntPtr h,IntPtr l){
                    uint p;GetWindowThreadProcessId(h,out p);RECT c;var o=new POINT();
                    if(p!=(uint)pid || !IsWindowVisible(h) || IsIconic(h) || !GetClientRect(h,out c) || !ClientToScreen(h,ref o))return true;
                    int w=c.Right-c.Left,ht=c.Bottom-c.Top;
                    if(w>=320 && ht>=240 && (long)w*ht>area){area=(long)w*ht;found=h;result=new[]{o.X,o.Y,w,ht};}
                    return true;},IntPtr.Zero);
                best=found;if(result==null)return null;
                // ddagrab output 0 is the main display, whose top left is (0,0) on the virtual desktop.
                if(!OnMainDisplay(result)){Note="Video waits: the game window is not entirely on the main display.";return null;}
                return result;
            }finally{if(old!=IntPtr.Zero)SetThreadDpiAwarenessContext(old);}
        }
        void Start(IntPtr h,int[] r)
        {
            SetWindowPos(h,(IntPtr)(-1),0,0,0,0,0x13);                     // HWND_TOPMOST; no move, size or activation
            int w=r[2]-r[2]%2,ht=r[3]-r[3]%2;
            string source="ddagrab=output_idx=0:framerate=60:offset_x="+r[0]+":offset_y="+r[1]+":video_size="+w+"x"+ht+":draw_mouse=0";
            string name=Segments.Count==0?"capture.mkv":"capture-"+(Segments.Count+1)+".mkv";
            foreach(var encoder in Encoders){
                var info=new ProcessStartInfo(ffmpegPath,"-hide_banner -loglevel error -nostats -use_wallclock_as_timestamps 1 -f lavfi -i \""+source+"\" -copyts "+encoder[1]+" -g 120 -y \""+Path.Combine(folder,name)+"\""){UseShellExecute=false,RedirectStandardInput=true,CreateNoWindow=true};
                var p=Process.Start(info);
                if(p.WaitForExit(1500)){p.Dispose();continue;}                // this encoder is not available here
                ffmpeg=p;window=h;rect=r;if(Note!=null && Note.StartsWith("Video waits"))Note=null;
                Segments.Add(new VideoSegment {File=name,Encoder=encoder[0],X=r[0],Y=r[1],Width=w,Height=ht,StartedUnixMs=WallClock.UnixMs()});
                if(encoder[0]=="libx264")Note="No GPU video encoder answered: x264 runs on the CPU and lowers the frame rate of every mode.";
                return;
            }
            failed=true;Note="Video capture could not start: ffmpeg found no working encoder.";
        }
        public void Stop()
        {
            if(ffmpeg==null)return;
            try{if(!ffmpeg.HasExited){ffmpeg.StandardInput.Write('q');ffmpeg.StandardInput.Flush();}}catch{}
            try{if(!ffmpeg.WaitForExit(20000))ffmpeg.Kill();}catch{}
            ffmpeg.Dispose();ffmpeg=null;Segments[Segments.Count-1].StoppedUnixMs=WallClock.UnixMs();
            if(IsWindow(window))SetWindowPos(window,(IntPtr)(-2),0,0,0,0,0x13);   // HWND_NOTOPMOST
            candidate=null;
        }
        public void Save()
        {
            if(Segments.Count==0)return;
            var json=new JavaScriptSerializer();
            File.WriteAllText(Path.Combine(folder,"capture.json"),json.Serialize(new Dictionary<string,object>{{"segments",Segments},{"fps",60},{"benchmark",BenchStart>0?(object)new Dictionary<string,object>{{"startUnixMs",BenchStart},{"endUnixMs",BenchEnd}}:null},{"timestamps","UTC wall-clock seconds; run.json ClockZeroUnixMs + game_clock_ms is the same clock"}}),new UTF8Encoding(false));
        }
        public void Dispose(){Stop();}
    }
}
