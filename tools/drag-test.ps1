# Starts the game, then drags its title bar 200 px to the right and reports whether the window moved.
param([int]$Wait = 20)
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
Add-Type @"
using System;
using System.Runtime.InteropServices;
public static class W {
  [StructLayout(LayoutKind.Sequential)] public struct RECT { public int L, T, R, B; }
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
  [DllImport("user32.dll")] public static extern bool SetCursorPos(int x, int y);
  [DllImport("user32.dll")] public static extern void mouse_event(uint f, uint dx, uint dy, uint d, UIntPtr e);
  [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
  [DllImport("user32.dll")] public static extern bool IsHungAppWindow(IntPtr h);
  [DllImport("user32.dll")] public static extern int GetWindowLong(IntPtr h, int i);
  [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
}
"@
[W]::SetProcessDPIAware() | Out-Null
$p = Start-Process -FilePath (Join-Path $root "build\main\bin\SonicHeroes.exe") -ArgumentList "`"$root\game`"" -PassThru
Start-Sleep -Seconds $Wait
$p.Refresh()
$h = $p.MainWindowHandle
$r = New-Object W+RECT
[W]::GetWindowRect($h, [ref]$r) | Out-Null
"before: $($r.L),$($r.T) $($r.R)x$($r.B) hung=$([W]::IsHungAppWindow($h)) style=0x{0:X8}" -f [W]::GetWindowLong($h, -16)
[W]::SetForegroundWindow($h) | Out-Null
Start-Sleep -Milliseconds 300
$x = [int](($r.L + $r.R) / 2); $y = $r.T + 20
[W]::SetCursorPos($x, $y) | Out-Null
[W]::mouse_event(0x2, 0, 0, 0, [UIntPtr]::Zero)
for ($i = 1; $i -le 20; $i++) { [W]::SetCursorPos($x + $i * 10, $y) | Out-Null; Start-Sleep -Milliseconds 20 }
[W]::mouse_event(0x4, 0, 0, 0, [UIntPtr]::Zero)
Start-Sleep -Milliseconds 500
$r2 = New-Object W+RECT
[W]::GetWindowRect($h, [ref]$r2) | Out-Null
"after:  $($r2.L),$($r2.T) moved=$($r2.L - $r.L)"
Stop-Process -Id $p.Id -Force
