# me_quick_launch.ps1 - launches the inspected retail Mirror's Edge with its UE3 arguments temporarily unlocked; prints the game's process id.
#   me_quick_launch.ps1 -Exe <...\Binaries\MirrorsEdge.exe> [-Url factory_p?LoadCheckpoint=Pursuit_chase] [-Width 1280] [-Height 720]
# The suspended process is patched before its entry point; no executable is written. A failure terminates only the new, still-suspended process.
# Bootstrap layout verified against MirrorsEdgeTweaks CommandLineUnlockHelper.cs. Was tools/me_quick_launch.py (same checks, same bytes); in
# PowerShell so the test scene needs no Python.
param(
    [Parameter(Mandatory = $true)][string]$Exe,
    [string]$Url = 'factory_p?LoadCheckpoint=Pursuit_chase',
    [int]$Width = 1280,
    [int]$Height = 720,
    [switch]$Fullscreen,
    [switch]$NoResume                                          # tests: patch and verify, then terminate instead of starting the game
)
$ErrorActionPreference = 'Stop'
$sha = 'a0f653b63b299d5d3899b8b4fa6e4d47eeb390bf26b1f020710482eabfe297f0'

if (-not ('MeQuickLaunch' -as [type])) {
    Add-Type -TypeDefinition @'
using System;
using System.ComponentModel;
using System.Runtime.InteropServices;
using System.Text;

public static class MeQuickLaunch
{
    const int Address = 0x10EB3A4;
    static readonly byte[] Stock = Hex("83c40885c0740768b83ccc01eb1d684c3dcc0156e83341ffff83c40885c0b86c3dcc017505b8903dcc0150");
    static readonly byte[] Patch = PatchBytes();

    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
    struct StartupInfo
    {
        public int cb; public string reserved, desktop, title;
        public int x, y, width, height, charsX, charsY, fill, flags;
        public short show, reservedSize; public IntPtr reservedPtr, stdin, stdout, stderr;
    }
    [StructLayout(LayoutKind.Sequential)]
    struct ProcessInfo { public IntPtr process, thread; public int pid, tid; }

    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    static extern bool CreateProcessW(string app, StringBuilder command, IntPtr processAttributes, IntPtr threadAttributes, bool inherit, int flags,
                                      IntPtr environment, string directory, ref StartupInfo startup, out ProcessInfo info);
    [DllImport("kernel32.dll", SetLastError = true)] static extern bool ReadProcessMemory(IntPtr process, IntPtr address, byte[] buffer, IntPtr size, out IntPtr count);
    [DllImport("kernel32.dll", SetLastError = true)] static extern bool WriteProcessMemory(IntPtr process, IntPtr address, byte[] buffer, IntPtr size, out IntPtr count);
    [DllImport("kernel32.dll", SetLastError = true)] static extern bool VirtualProtectEx(IntPtr process, IntPtr address, IntPtr size, int protect, out int old);
    [DllImport("kernel32.dll", SetLastError = true)] static extern bool FlushInstructionCache(IntPtr process, IntPtr address, IntPtr size);
    [DllImport("kernel32.dll", SetLastError = true)] static extern uint ResumeThread(IntPtr thread);
    [DllImport("kernel32.dll", SetLastError = true)] static extern bool TerminateProcess(IntPtr process, uint code);
    [DllImport("kernel32.dll", SetLastError = true)] static extern bool CloseHandle(IntPtr handle);

    static byte[] Hex(string s) { var b = new byte[s.Length / 2]; for (int i = 0; i < b.Length; ++i) b[i] = Convert.ToByte(s.Substring(i * 2, 2), 16); return b; }
    static byte[] PatchBytes()                                  // the stock bytes up to the check, then jmp +1 / push esi, then nops
    {
        var p = new byte[Stock.Length];
        Array.Copy(Stock, p, 12); p[12] = 0xEB; p[13] = 0x01; p[14] = 0x56;
        for (int i = 15; i < p.Length; ++i) p[i] = 0x90;
        return p;
    }
    static void Check(bool ok) { if (!ok) throw new Win32Exception(Marshal.GetLastWin32Error()); }
    static bool Same(byte[] a, byte[] b) { if (a.Length != b.Length) return false; for (int i = 0; i < a.Length; ++i) if (a[i] != b[i]) return false; return true; }

    // Python's subprocess.list2cmdline: the C runtime's quoting rules
    public static string CommandLine(string[] args)
    {
        var r = new StringBuilder();
        foreach (var arg in args)
        {
            if (r.Length > 0) r.Append(' ');
            bool quote = arg.Length == 0 || arg.IndexOf(' ') >= 0 || arg.IndexOf('\t') >= 0;
            if (quote) r.Append('"');
            int backslashes = 0;
            foreach (char c in arg)
            {
                if (c == '\\') { ++backslashes; continue; }
                if (c == '"') { r.Append('\\', backslashes * 2 + 1); r.Append('"'); }
                else { r.Append('\\', backslashes); r.Append(c); }
                backslashes = 0;
            }
            r.Append('\\', quote ? backslashes * 2 : backslashes);
            if (quote) r.Append('"');
        }
        return r.ToString();
    }

    public static int Launch(string exe, string[] args, string directory, bool resume)
    {
        var si = new StartupInfo(); si.cb = Marshal.SizeOf(typeof(StartupInfo));
        ProcessInfo pi;
        Check(CreateProcessW(exe, new StringBuilder(CommandLine(args)), IntPtr.Zero, IntPtr.Zero, false, 4 /* CREATE_SUSPENDED */, IntPtr.Zero, directory, ref si, out pi));
        bool resumed = false;
        try
        {
            var at = new IntPtr(Address); var size = new IntPtr(Stock.Length); var got = new byte[Stock.Length]; IntPtr count;
            Check(ReadProcessMemory(pi.process, at, got, size, out count));
            if (count.ToInt64() != Stock.Length || !Same(got, Stock)) throw new InvalidOperationException("Command line bootstrap signature mismatch");
            int old, ignored;
            Check(VirtualProtectEx(pi.process, at, size, 0x40 /* PAGE_EXECUTE_READWRITE */, out old));
            Check(WriteProcessMemory(pi.process, at, Patch, size, out count));
            if (count.ToInt64() != Patch.Length) throw new InvalidOperationException("Incomplete bootstrap patch");
            Check(ReadProcessMemory(pi.process, at, got, size, out count));
            if (!Same(got, Patch)) throw new InvalidOperationException("Bootstrap patch verification failed");
            Check(VirtualProtectEx(pi.process, at, size, old, out ignored));
            Check(FlushInstructionCache(pi.process, at, size));
            if (!resume) return pi.pid;                         // the finally block terminates it
            if (ResumeThread(pi.thread) == 0xFFFFFFFF) throw new Win32Exception(Marshal.GetLastWin32Error());
            resumed = true;
            return pi.pid;
        }
        finally
        {
            if (!resumed) TerminateProcess(pi.process, 1);
            CloseHandle(pi.thread); CloseHandle(pi.process);
        }
    }
}
'@
}

$Exe = [IO.Path]::GetFullPath($Exe)
$hasher = [Security.Cryptography.SHA256]::Create()
try { $stream = [IO.File]::OpenRead($Exe); try { $actual = ([BitConverter]::ToString($hasher.ComputeHash($stream)) -replace '-', '').ToLowerInvariant() } finally { $stream.Dispose() } } finally { $hasher.Dispose() }
if ($actual -ne $sha) { throw 'Unsupported executable; no process launched' }
$arguments = [string[]]@($Exe, $Url, $(if($Fullscreen){'-fullscreen'}else{'-windowed'}), "-ResX=$Width", "-ResY=$Height", '-nostartupmovies')
try { [MeQuickLaunch]::Launch($Exe, $arguments, [IO.Path]::GetDirectoryName($Exe), -not $NoResume) }
catch { throw $_.Exception.GetBaseException().Message }       # the launcher's own message, not PowerShell's "Exception calling Launch" wrapper
