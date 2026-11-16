// Loaded by the opt-in launcher. Consumer owns disk I/O; the game only writes RAM.
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.IO.MemoryMappedFiles;
using System.Threading;
using System.Web.Script.Serialization;

namespace FixPhysx {
    public sealed class PhysXCallCapture {
        volatile bool stop;
        Thread thread;
        readonly int pid;
        readonly string folder;
        readonly long limit;
        public string Error { get; private set; }
        public PhysXCallCapture(int processId,string outputDirectory,int maxMB) {
            pid=processId;folder=outputDirectory;limit=(long)maxMB*1024*1024;
        }
        public void Start() { thread=new Thread(Run);thread.IsBackground=true;thread.Start(); }
        public void Stop() { stop=true;if(thread!=null&&!thread.Join(5000))throw new IOException("Call trace collector did not finish; capture may be incomplete."); }
        static string Name(uint kind) {
            string[] names={"unknown","NxScene.simulate","NxScene.fetchResults","NxScene.checkResults","collision_dispatch","collision_packet","native_collision","cloth_system","frame_marker","native_packet_dispatch","packet_bypass","packet_shapes","packet_split","packet_split_guard"};
            if(kind==14)return "sleep_lookup";if(kind==15)return "sleep_prepare";if(kind==16)return "sleep_finish";
            return kind<names.Length?names[kind]:"unknown";
        }
        sealed class Stats { public long Count;public double Total,Max; }
        bool Exited() { try { using(var process=Process.GetProcessById(pid))return process.HasExited; } catch(ArgumentException) { return true; } }
        void Run() {
            MemoryMappedFile map=null;MemoryMappedViewAccessor view=null;
            var stats=new Dictionary<string,Stats>();long saved=0,omitted=0,dropped=0;uint pending=0,mask=0;
            long frequency=0,epoch=0,minStart=long.MaxValue,maxEnd=0;bool mapped=false,processExited=false;
            try {
                var wait=Stopwatch.StartNew();
                while(!stop && !Exited() && wait.Elapsed.TotalSeconds<60) {
                    try {map=MemoryMappedFile.OpenExisting("PhysXParCalls_"+pid,MemoryMappedFileRights.ReadWrite);break;}
                    catch(FileNotFoundException){Thread.Sleep(10);}
                }
                if(map==null)throw new IOException("No call trace mapping appeared before timeout/process exit.");
                view=map.CreateViewAccessor(0,0,MemoryMappedFileAccess.ReadWrite);
                for(int i=0;i<100&&view.ReadUInt32(0)!=0x54435850;i++)Thread.Sleep(5);
                if(view.ReadUInt32(0)!=0x54435850 || view.ReadUInt32(4)!=1 || view.ReadUInt32(8)!=48)throw new IOException("Unsupported call trace layout.");
                mapped=true;uint capacity=view.ReadUInt32(12);if(capacity!=65536)throw new IOException("Unexpected trace capacity.");
                frequency=view.ReadInt64(32);epoch=view.ReadInt64(40);if(frequency<=0)throw new IOException("Invalid trace clock.");
                byte[] header=new byte[128],record=new byte[48];uint tail=view.ReadUInt32(20);int exitIdle=0;
                using(var output=new FileStream(Path.Combine(folder,"physx-calls.bin"),FileMode.Create,FileAccess.Write,FileShare.Read,65536)) {
                    view.ReadArray(0,header,0,128);output.Write(header,0,128);
                    while(true) {
                        uint head=view.ReadUInt32(16);int batch=0;
                        while(tail!=head && batch++<8192) {
                            long offset=128L+(tail&(capacity-1))*48L;
                            if(view.ReadInt32(offset)!=1)break;
                            Thread.MemoryBarrier();view.ReadArray(offset,record,0,48);
                            if(output.Position+48<=limit) {
                                output.Write(record,0,48);saved++;
                                uint kind=BitConverter.ToUInt32(record,4);
                                long start=BitConverter.ToInt64(record,16),duration=BitConverter.ToInt64(record,24);
                                minStart=Math.Min(minStart,start);maxEnd=Math.Max(maxEnd,start+duration);
                                string key=Name(kind);Stats item;
                                if(!stats.TryGetValue(key,out item)){item=new Stats();stats[key]=item;}
                                double ms=duration*1000.0/frequency;item.Count++;item.Total+=ms;item.Max=Math.Max(item.Max,ms);
                            } else omitted++;
                            view.Write(offset,0);Thread.MemoryBarrier();tail++;view.Write(20,tail);
                        }
                        processExited=Exited();
                        if(stop||processExited) {
                            if(tail==view.ReadUInt32(16))break;
                            if(batch<=1){if(++exitIdle>=20)break;}else exitIdle=0;
                        }
                        if(batch<=1)Thread.Sleep(5);
                    }
                    // The mapping remains valid after game exit because this process owns it.
                    dropped=view.ReadInt64(24);pending=unchecked(view.ReadUInt32(16)-tail);mask=view.ReadUInt32(52);
                    view.ReadArray(0,header,0,128);output.Position=0;output.Write(header,0,128);output.Flush(true);
                }
            } catch(Exception ex) {Error=ex.ToString();}
            finally {
                if(view!=null){dropped=view.ReadInt64(24);mask=view.ReadUInt32(52);view.Dispose();}if(map!=null)map.Dispose();
                var functions=new List<object>();foreach(var pair in stats)functions.Add(new {function=pair.Key,calls=pair.Value.Count,total_inclusive_ms=pair.Value.Total,average_ms=pair.Value.Count>0?pair.Value.Total/pair.Value.Count:0,maximum_ms=pair.Value.Max});
                var report=new {schema=1,pid=pid,mapping_opened=mapped,recorded_calls=saved,dropped_records=dropped,not_saved_by_file_limit=omitted,pending_records_at_end=pending,
                    process_exited=processExited,installed_mask=mask,qpc_frequency=frequency,qpc_epoch=epoch,first_record_ms=minStart==long.MaxValue?0:(minStart-epoch)*1000.0/frequency,
                    last_record_end_ms=maxEnd==0?0:(maxEnd-epoch)*1000.0/frequency,error=Error,functions=functions,
                    coverage="Intercepted scene simulate/fetch/check, collision dispatcher, native packet dispatcher, packet adapter, native collisions, cloth system and frame markers. Not every public API or internal helper; hook installation can occur after scene startup.",
                    timing="Inclusive wall time. Nested and concurrent calls overlap; do not add totals as frame time or CPU time. Frame marker c holds frame interval in microseconds. Profiling adds overhead."};
                try {File.WriteAllText(Path.Combine(folder,"physx-calls-summary.json"),new JavaScriptSerializer().Serialize(report));}
                catch(Exception ex){Error=ex.ToString();}
            }
        }
    }
}
