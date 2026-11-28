# Dot-source: Start-GameHidden <exe> <args> -> System.Diagnostics.Process
# Starts the process on a separate Win32 desktop ("SHTest") that is never switched to, so test runs
# do not appear on the user's screen. Pad input (SH_AUTOINPUT) and frame captures (SH_BURST) work
# inside the game; window screenshots (PrintWindow) do not.
if (-not ("HiddenDesktop" -as [type])) {
Add-Type @"
using System;
using System.Runtime.InteropServices;
public static class HiddenDesktop {
  [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
  struct STARTUPINFO {
    public int cb; public string lpReserved; public string lpDesktop; public string lpTitle;
    public int dwX, dwY, dwXSize, dwYSize, dwXCountChars, dwYCountChars, dwFillAttribute, dwFlags;
    public short wShowWindow, cbReserved2; public IntPtr lpReserved2, hStdInput, hStdOutput, hStdError;
  }
  [StructLayout(LayoutKind.Sequential)]
  struct PROCESS_INFORMATION { public IntPtr hProcess, hThread; public int dwProcessId, dwThreadId; }
  [DllImport("user32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
  static extern IntPtr CreateDesktop(string name, IntPtr dev, IntPtr mode, int flags, uint access, IntPtr sa);
  [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
  static extern bool CreateProcess(string app, string cmd, IntPtr pa, IntPtr ta, bool inherit, uint flags,
                                   IntPtr env, string dir, ref STARTUPINFO si, out PROCESS_INFORMATION pi);
  [DllImport("kernel32.dll")] static extern bool CloseHandle(IntPtr h);
  static IntPtr desk;
  public static int Start(string exe, string args, string dir) {
    if (desk == IntPtr.Zero) desk = CreateDesktop("SHTest", IntPtr.Zero, IntPtr.Zero, 0, 0x10000000u, IntPtr.Zero);
    var si = new STARTUPINFO(); si.cb = Marshal.SizeOf(si); si.lpDesktop = "SHTest";
    PROCESS_INFORMATION pi;
    if (!CreateProcess(exe, "\"" + exe + "\" " + args, IntPtr.Zero, IntPtr.Zero, false, 0, IntPtr.Zero, dir, ref si, out pi))
      throw new System.ComponentModel.Win32Exception();
    CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    return pi.dwProcessId;
  }
}
"@
}
function Start-GameHidden([string]$Exe, [string]$Arguments) {
  $id = [HiddenDesktop]::Start($Exe, $Arguments, (Split-Path -Parent $Exe))
  Get-Process -Id $id
}
