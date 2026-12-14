# Copyright (c) 2026 Error7E35 Studio
# See the repository LICENSE.txt for Blue Engine licensing terms.
param(
    [string]$Api = 'DX12',
    [int]$Seconds = 15
)

# Capture native debugger output without requiring a Visual Studio session.
# Only the child launched by this probe is closed when the time limit expires.
$workspace = Split-Path $PSScriptRoot -Parent
$runtime = Join-Path $workspace 'game/Windows'
$exe = Join-Path $runtime 'betest.exe'
$log = Join-Path $runtime ('logs/graphics-debug-' + $Api + '.log')

Add-Type -TypeDefinition @'
using System;
using System.IO;
using System.Text;
using System.Diagnostics;
using System.Runtime.InteropServices;

public static class GraphicsDebugProbe
{
    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
    struct STARTUPINFO {
        public int cb; public string reserved, desktop, title;
        public uint x, y, width, height, charsX, charsY, fill, flags;
        public ushort show, reservedSize; public IntPtr reservedPtr, stdin, stdout, stderr;
    }
    [StructLayout(LayoutKind.Sequential)]
    struct PROCESS_INFORMATION {
        public IntPtr process, thread; public uint pid, tid;
    }
    [DllImport("kernel32.dll", CharSet=CharSet.Unicode, SetLastError=true)]
    static extern bool CreateProcessW(string app, StringBuilder command, IntPtr pa,
        IntPtr ta, bool inherit, uint flags, IntPtr environment, string cwd,
        ref STARTUPINFO startup, out PROCESS_INFORMATION info);
    [DllImport("kernel32.dll", SetLastError=true)]
    static extern bool WaitForDebugEventEx(IntPtr data, uint timeout);
    [DllImport("kernel32.dll")]
    static extern bool ContinueDebugEvent(uint pid, uint tid, uint status);
    [DllImport("kernel32.dll")]
    static extern bool ReadProcessMemory(IntPtr process, IntPtr address, byte[] data,
        UIntPtr size, out UIntPtr read);
    [DllImport("kernel32.dll")]
    static extern bool CloseHandle(IntPtr handle);
    [DllImport("kernel32.dll")]
    static extern bool TerminateProcess(IntPtr process, uint code);
    [DllImport("kernel32.dll")]
    static extern uint WaitForSingleObject(IntPtr handle, uint ms);
    delegate bool EnumWindow(IntPtr hwnd, IntPtr param);
    [DllImport("user32.dll")]
    static extern bool EnumWindows(EnumWindow callback, IntPtr param);
    [DllImport("user32.dll")]
    static extern uint GetWindowThreadProcessId(IntPtr hwnd, out uint pid);
    [DllImport("user32.dll")]
    static extern bool PostMessageW(IntPtr hwnd, uint msg, IntPtr wparam, IntPtr lparam);

    public static void Run(string exe, string cwd, string api, string log, int seconds)
    {
        if (IntPtr.Size != 8) throw new Exception("Run in 64-bit PowerShell.");
        var start = new STARTUPINFO(); start.cb = Marshal.SizeOf(start);
        start.flags = 1; start.show = 0;
        PROCESS_INFORMATION child;
        var command = new StringBuilder("\"" + exe + "\" -Graphics_API=" + api);
        if (!CreateProcessW(exe, command, IntPtr.Zero, IntPtr.Zero, false,
            2 | 0x08000000, IntPtr.Zero, cwd, ref start, out child))
            throw new System.ComponentModel.Win32Exception(Marshal.GetLastWin32Error());
        IntPtr buffer = Marshal.AllocHGlobal(176);
        bool exited = false, closeRequested = false, terminated = false;
        var timer = Stopwatch.StartNew();
        try {
            using (var writer = new StreamWriter(log, false, new UTF8Encoding(false))) {
                writer.AutoFlush = true;
                writer.WriteLine("PID=" + child.pid + " API=" + api);
                while (!exited && timer.Elapsed.TotalSeconds < seconds + 10) {
                    if (timer.Elapsed.TotalSeconds >= seconds && !closeRequested) {
                        closeRequested = true;
                        writer.WriteLine("Probe requesting WM_CLOSE.");
                        EnumWindows((window, unused) => {
                            uint pid; GetWindowThreadProcessId(window, out pid);
                            if (pid == child.pid) PostMessageW(window, 0x0010, IntPtr.Zero, IntPtr.Zero);
                            return true;
                        }, IntPtr.Zero);
                    }
                    if (timer.Elapsed.TotalSeconds >= seconds + 5 && !terminated) {
                        writer.WriteLine("Probe timeout; terminating its own child.");
                        TerminateProcess(child.process, 124); terminated = true;
                    }
                    if (!WaitForDebugEventEx(buffer, 100)) continue;
                    int code = Marshal.ReadInt32(buffer, 0);
                    uint pidEvent = (uint)Marshal.ReadInt32(buffer, 4);
                    uint tidEvent = (uint)Marshal.ReadInt32(buffer, 8);
                    uint status = 0x00010002;
                    if (code == 8) {
                        IntPtr address = Marshal.ReadIntPtr(buffer, 16);
                        bool unicode = Marshal.ReadInt16(buffer, 24) != 0;
                        int length = (ushort)Marshal.ReadInt16(buffer, 26);
                        byte[] bytes = new byte[length * (unicode ? 2 : 1)];
                        UIntPtr read;
                        if (bytes.Length > 0 && ReadProcessMemory(child.process, address,
                            bytes, (UIntPtr)bytes.Length, out read)) {
                            int count = (int)read.ToUInt64();
                            string message = (unicode ? Encoding.Unicode : Encoding.Default)
                                .GetString(bytes, 0, count);
                            int terminator = message.IndexOf('\0');
                            if (terminator >= 0) message = message.Substring(0, terminator);
                            writer.WriteLine(message.TrimEnd('\r', '\n'));
                        }
                    } else if (code == 1) {
                        uint exception = (uint)Marshal.ReadInt32(buffer, 16);
                        writer.WriteLine("Exception=0x" + exception.ToString("X8") +
                            " firstChance=" + Marshal.ReadInt32(buffer, 168));
                        if (exception != 0x80000003 && exception != 0x80000004)
                            status = 0x80010001;
                    } else if (code == 5) {
                        writer.WriteLine("ExitCode=" + (uint)Marshal.ReadInt32(buffer, 16));
                        exited = true;
                    } else if (code == 3 || code == 6) {
                        IntPtr file = Marshal.ReadIntPtr(buffer, 16);
                        if (file != IntPtr.Zero && file != new IntPtr(-1)) CloseHandle(file);
                    } else if (code == 2) {
                        CloseHandle(Marshal.ReadIntPtr(buffer, 16));
                    }
                    ContinueDebugEvent(pidEvent, tidEvent, status);
                }
            }
        } finally {
            if (!exited) { TerminateProcess(child.process, 124); WaitForSingleObject(child.process, 2000); }
            Marshal.FreeHGlobal(buffer); CloseHandle(child.thread); CloseHandle(child.process);
        }
        Console.WriteLine("Debug log: " + log);
    }
}
'@

[GraphicsDebugProbe]::Run($exe, $runtime, $Api, $log, $Seconds)
