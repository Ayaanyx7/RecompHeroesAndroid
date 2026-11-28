# Runs the game, captures the game window after N seconds into build\shot.png, then closes it.
param([int]$Seconds = 25, [int]$Shots = 1, [int]$Interval = 3)
$root = Split-Path -Parent $PSScriptRoot
Add-Type -AssemblyName System.Drawing
Add-Type @"
using System;
using System.Runtime.InteropServices;
public static class W {
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
  [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
  [StructLayout(LayoutKind.Sequential)] public struct RECT { public int L, T, R, B; }
}
"@
Remove-Item Env:SH_TRACE_PC -ErrorAction SilentlyContinue
$p = Start-Process -FilePath (Join-Path $root "build\main\bin\SonicHeroes.exe") -ArgumentList "`"$root\game`"" -PassThru
Start-Sleep -Seconds $Seconds
$p.Refresh()
if ($p.HasExited) { "exited: $($p.ExitCode)"; Get-Content (Join-Path $root "build\main\bin\SonicHeroes.log") -Tail 10; exit }
$h = $p.MainWindowHandle
[W]::SetForegroundWindow($h) | Out-Null
for ($i = 0; $i -lt $Shots; $i++) {
  Start-Sleep -Milliseconds 300
  $r = New-Object W+RECT
  [W]::GetWindowRect($h, [ref]$r) | Out-Null
  $w = $r.R - $r.L; $hh = $r.B - $r.T
  $bmp = New-Object System.Drawing.Bitmap $w, $hh
  $g = [System.Drawing.Graphics]::FromImage($bmp)
  $g.CopyFromScreen($r.L, $r.T, 0, 0, $bmp.Size)
  $out = Join-Path $root "build\shot$i.png"
  $bmp.Save($out); "saved $out"
  if ($i -lt $Shots - 1) { Start-Sleep -Seconds $Interval }
}
Stop-Process -Id $p.Id -Force
Get-Content (Join-Path $root "build\main\bin\SonicHeroes.log") -Tail 5
