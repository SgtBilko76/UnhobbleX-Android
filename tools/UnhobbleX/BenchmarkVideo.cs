using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;
using System.Web.Script.Serialization;

namespace UnhobbleX
{
    static class WallClock
    {
        [DllImport("kernel32.dll")] static extern void GetSystemTimePreciseAsFileTime(out long fileTime);
        // UTC milliseconds since 1970, sub-millisecond resolution: the clock ffmpeg stamps captured frames with.
        public static double UnixMs(){long t;GetSystemTimePreciseAsFileTime(out t);return (t-116444736000000000L)/10000.0;}
    }
    sealed class VideoSegment {public string File,Encoder;public int X,Y,Width,Height;public double StartedUnixMs,StoppedUnixMs,FirstFrameUnixMs;public bool Audio;}

    // Records everything the default playback device plays (WASAPI loopback: the game, and any other sound on the PC) to a WAV file,
    // for BenchmarkVideo to mux into its capture. Windows sends no packets while nothing plays, so gaps are filled with silence from
    // the packets' QPC positions: the file stays in step with the wall clock from StartedUnixMs on.
    sealed class LoopbackAudio : IDisposable
    {
        [ComImport,Guid("A95664D2-9614-4F35-A746-DE8DB63617E6"),InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
        interface IMMDeviceEnumerator {[PreserveSig] int EnumAudioEndpoints(int flow,int mask,out IntPtr devices);[PreserveSig] int GetDefaultAudioEndpoint(int flow,int role,out IMMDevice device);}
        [ComImport,Guid("D666063F-1587-4E43-81F1-B948E807363F"),InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
        interface IMMDevice {[PreserveSig] int Activate(ref Guid iid,int context,IntPtr parameters,[MarshalAs(UnmanagedType.IUnknown)] out object result);}
        [ComImport,Guid("1CB9AD4C-DBFA-4c32-B178-C2F568A703B2"),InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
        interface IAudioClient {
            [PreserveSig] int Initialize(int shareMode,int flags,long bufferDuration,long periodicity,IntPtr format,IntPtr session);
            [PreserveSig] int GetBufferSize(out uint frames);
            [PreserveSig] int GetStreamLatency(out long latency);
            [PreserveSig] int GetCurrentPadding(out uint frames);
            [PreserveSig] int IsFormatSupported(int shareMode,IntPtr format,out IntPtr closest);
            [PreserveSig] int GetMixFormat(out IntPtr format);
            [PreserveSig] int GetDevicePeriod(out long period,out long minimum);
            [PreserveSig] int Start();
            [PreserveSig] int Stop();
            [PreserveSig] int Reset();
            [PreserveSig] int SetEventHandle(IntPtr handle);
            [PreserveSig] int GetService(ref Guid iid,[MarshalAs(UnmanagedType.IUnknown)] out object result);
        }
        [ComImport,Guid("C8ADBD64-E71E-48a0-A4DE-185C395CD317"),InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
        interface IAudioCaptureClient {
            [PreserveSig] int GetBuffer(out IntPtr data,out uint frames,out uint flags,out ulong devicePosition,out ulong qpcPosition);
            [PreserveSig] int ReleaseBuffer(uint frames);
            [PreserveSig] int GetNextPacketSize(out uint frames);
        }
        public readonly string WavPath;
        public double StartedUnixMs;
        public long Frames;         // sample frames written, silence included
        public string Error;
        readonly Thread thread;readonly ManualResetEvent ready=new ManualResetEvent(false);volatile bool stopping;
        public LoopbackAudio(string path)
        {
            WavPath=path;thread=new Thread(Run) {IsBackground=true,Name="Loopback audio"};
            thread.SetApartmentState(ApartmentState.MTA);thread.Start();
            if(!ready.WaitOne(5000) && Error==null)Error="the sound device did not answer";
        }
        public bool Recording {get{return Error==null && thread.IsAlive;}}
        static double Qpc100ns(){return Stopwatch.GetTimestamp()*1e7/Stopwatch.Frequency;}
        void Run()
        {
            IAudioClient client=null;IntPtr format=IntPtr.Zero;FileStream file=null;
            try{
                var enumerator=(IMMDeviceEnumerator)Activator.CreateInstance(Type.GetTypeFromCLSID(new Guid("BCDE0395-E52F-467C-8E3D-C4579291692E")));
                IMMDevice device;Check(enumerator.GetDefaultAudioEndpoint(0,0,out device),"no playback device");     // eRender, eConsole
                var clientId=typeof(IAudioClient).GUID;object o;Check(device.Activate(ref clientId,23,IntPtr.Zero,out o),"the playback device could not be opened");client=(IAudioClient)o;
                Check(client.GetMixFormat(out format),"the playback format could not be read");
                int formatSize=18+Marshal.ReadInt16(format,16),rate=Marshal.ReadInt32(format,4),block=Marshal.ReadInt16(format,12);
                Check(client.Initialize(0,0x00020000,10000000,0,format,IntPtr.Zero),"loopback recording could not start");   // shared, AUDCLNT_STREAMFLAGS_LOOPBACK, 1 s buffer
                var captureId=typeof(IAudioCaptureClient).GUID;Check(client.GetService(ref captureId,out o),"loopback recording could not start");var capture=(IAudioCaptureClient)o;
                var header=new byte[formatSize];Marshal.Copy(format,header,0,formatSize);
                file=new FileStream(WavPath,FileMode.Create,FileAccess.Write,FileShare.Read);
                var w=new BinaryWriter(file);
                w.Write(Encoding.ASCII.GetBytes("RIFF"));w.Write(0);w.Write(Encoding.ASCII.GetBytes("WAVEfmt "));w.Write(formatSize);w.Write(header);w.Write(Encoding.ASCII.GetBytes("data"));w.Write(0);
                long dataStart=file.Position;
                Check(client.Start(),"loopback recording could not start");
                double start=Qpc100ns();StartedUnixMs=WallClock.UnixMs();ready.Set();
                var buffer=new byte[block*rate];var silence=new byte[block*rate/10];
                Action<long> pad=delegate(long until){while(Frames<until){int n=(int)Math.Min(until-Frames,silence.Length/block);w.Write(silence,0,n*block);Frames+=n;}};
                while(!stopping){
                    Thread.Sleep(10);uint size;
                    while(!stopping && capture.GetNextPacketSize(out size)==0 && size>0){
                        IntPtr data;uint frames,flags;ulong position,qpc;
                        if(capture.GetBuffer(out data,out frames,out flags,out position,out qpc)!=0)break;
                        long expected=(long)(((double)qpc-start)*rate/1e7);
                        if(expected-Frames>rate/50)pad(expected);                                                  // Windows sent nothing for a while: silence
                        int bytes=(int)frames*block;if(bytes>buffer.Length)buffer=new byte[bytes];
                        if((flags&2)!=0)Array.Clear(buffer,0,bytes);else Marshal.Copy(data,buffer,0,bytes);           // AUDCLNT_BUFFERFLAGS_SILENT
                        w.Write(buffer,0,bytes);Frames+=frames;capture.ReleaseBuffer(frames);
                    }
                }
                client.Stop();
                pad((long)((Qpc100ns()-start)*rate/1e7));                                                               // silence up to the stop
                long end=file.Position;file.Position=4;w.Write((int)(end-8));file.Position=dataStart-4;w.Write((int)(end-dataStart));w.Flush();
            }catch(Exception ex){if(Error==null)Error=ex.Message;}
            finally{
                if(file!=null)file.Dispose();if(format!=IntPtr.Zero)Marshal.FreeCoTaskMem(format);
                if(client!=null)Marshal.ReleaseComObject(client);ready.Set();
            }
        }
        static void Check(int hr,string what){if(hr<0)throw new Exception(what+" (0x"+hr.ToString("X8")+")");}
        public void Stop(){stopping=true;thread.Join(5000);}
        public void Dispose(){Stop();}
    }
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
        readonly bool recordAudio;LoopbackAudio audio;string audioNote;
        // With audio, everything the PC plays is recorded alongside each segment and muxed into it when the segment ends.
        public BenchmarkVideo(string runFolder,bool withAudio=false){folder=runFolder;recordAudio=withAudio;if(ffmpegPath==null){failed=true;Note="Video was not recorded: ffmpeg was not found (put it in PATH or its path in FFMPEG).";}}
        // A note about the sound, once the video is done (null when the sound went into every segment or was not asked for).
        public string AudioNote {get{return audioNote;}}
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
                if(recordAudio){
                    audio=new LoopbackAudio(Path.Combine(folder,Path.GetFileNameWithoutExtension(name)+".wav"));
                    if(!audio.Recording){audioNote="Sound was not recorded: "+audio.Error+".";audio.Dispose();audio=null;}
                }
                return;
            }
            failed=true;Note="Video capture could not start: ffmpeg found no working encoder.";
        }
        public void Stop()
        {
            if(ffmpeg==null)return;
            try{if(!ffmpeg.HasExited){ffmpeg.StandardInput.Write('q');ffmpeg.StandardInput.Flush();}}catch{}
            try{if(!ffmpeg.WaitForExit(20000))ffmpeg.Kill();}catch{}
            ffmpeg.Dispose();ffmpeg=null;var segment=Segments[Segments.Count-1];segment.StoppedUnixMs=WallClock.UnixMs();
            if(IsWindow(window))SetWindowPos(window,(IntPtr)(-2),0,0,0,0,0x13);   // HWND_NOTOPMOST
            candidate=null;
            LoopbackAudio a=audio;audio=null;if(a!=null)a.Stop();
            pending.Add(new KeyValuePair<VideoSegment,LoopbackAudio>(segment,a));
        }
        readonly List<KeyValuePair<VideoSegment,LoopbackAudio>> pending=new List<KeyValuePair<VideoSegment,LoopbackAudio>>();
        // After the last segment: each finished file starts at 0 and gets its sound (see Finish). Takes a few seconds per file, so it waits
        // for the run's end instead of delaying the next segment when the window moves.
        public void FinishSegments(){Stop();foreach(var item in pending)Finish(item.Key,item.Value);pending.Clear();}
        static readonly System.Globalization.CultureInfo Invariant=System.Globalization.CultureInfo.InvariantCulture;
        // The capture is recorded with wall-clock timestamps (seconds since 1970), which players show as a timeline of ~500,000 hours.
        // Once a segment ends it is rewritten (stream copy, no re-encode) to start at 0, with the wall-clock time of its first frame
        // kept as the file's WALLCLOCK_START tag and as FirstFrameUnixMs in capture.json, and with the sound muxed in when it was
        // recorded: the sound starts at its own StartedUnixMs, after the first frame (it starts once the encoder answered).
        // If the rewrite fails the wall-clock file stays as it was (tools/make_comparison_video.py reads both), and so does the WAV.
        void Finish(VideoSegment segment,LoopbackAudio a)
        {
            bool sound=a!=null && a.Error==null && a.Frames>0;
            if(a!=null && !sound)audioNote="Sound was not recorded: "+(a.Error??"no sound arrived")+".";
            string video=Path.Combine(folder,segment.File),rewritten=video+".final.mkv",keptSound=sound?" The sound is saved next to it as "+Path.GetFileName(a.WavPath)+".":"";
            try{
                double first=FirstTimestamp(video);
                if(double.IsNaN(first)){if(sound)audioNote="Sound was not added to the video: its start time could not be read."+keptSound;return;}
                string args="-hide_banner -loglevel error -nostats -i \""+video+"\""
                    +(sound?" -itsoffset "+(a.StartedUnixMs/1000-first).ToString("0.000000",Invariant)+" -i \""+a.WavPath+"\" -map 0:v -map 1:a -c:v copy -c:a aac -b:a 192k":" -map 0:v -c:v copy")
                    +" -metadata WALLCLOCK_START="+first.ToString("0.000000",Invariant)+" -y \""+rewritten+"\"";
                using(var p=Process.Start(new ProcessStartInfo(ffmpegPath,args){UseShellExecute=false,CreateNoWindow=true})){
                    if(!p.WaitForExit(180000)){try{p.Kill();}catch{}if(sound)audioNote="Sound was not added to the video: ffmpeg took too long."+keptSound;return;}
                    if(p.ExitCode!=0 || !File.Exists(rewritten)){if(sound)audioNote="Sound was not added to the video (ffmpeg exit code "+p.ExitCode+")."+keptSound;return;}
                }
                File.Delete(video);File.Move(rewritten,video);segment.FirstFrameUnixMs=first*1000;
                if(sound){File.Delete(a.WavPath);segment.Audio=true;}
            }catch(Exception ex){if(sound)audioNote="Sound was not added to the video: "+ex.Message+"."+keptSound;}
            finally{try{if(File.Exists(rewritten))File.Delete(rewritten);}catch{}}
        }
        // The first timestamp of a recorded file, in seconds, from ffmpeg's own summary ("Duration: ..., start: 1796243337.133000, ...").
        double FirstTimestamp(string video)
        {
            var info=new ProcessStartInfo(ffmpegPath,"-hide_banner -i \""+video+"\""){UseShellExecute=false,CreateNoWindow=true,RedirectStandardError=true};
            using(var p=Process.Start(info)){
                string text=p.StandardError.ReadToEnd();p.WaitForExit(20000);
                var m=System.Text.RegularExpressions.Regex.Match(text,@"start: (-?[0-9.]+)");double v;
                return m.Success && double.TryParse(m.Groups[1].Value,System.Globalization.NumberStyles.Float,Invariant,out v)?v:double.NaN;
            }
        }
        public void Save()
        {
            if(Segments.Count==0)return;
            var json=new JavaScriptSerializer();
            File.WriteAllText(Path.Combine(folder,"capture.json"),json.Serialize(new Dictionary<string,object>{{"segments",Segments},{"fps",60},{"benchmark",BenchStart>0?(object)new Dictionary<string,object>{{"startUnixMs",BenchStart},{"endUnixMs",BenchEnd}}:null},{"timestamps","Each file starts at 0; FirstFrameUnixMs (and the file's WALLCLOCK_START tag, in seconds) is the UTC wall-clock time of its first frame (0: the file kept wall-clock timestamps). run.json ClockZeroUnixMs + game_clock_ms is the same clock"}}),new UTF8Encoding(false));
        }
        public void Dispose(){FinishSegments();}
    }
}
