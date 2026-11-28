# Runs the game and plays a timeline of key presses / screenshots, then closes it.
#   -Timeline "8:{ENTER};10:j;12:shot;20:shot"   (seconds since launch; SendKeys syntax or 'shot')
param([string]$Timeline, [int]$Hold = 120, [switch]$TracePc)
$root = Split-Path -Parent $PSScriptRoot
Add-Type -AssemblyName System.Drawing
Add-Type @"
using System;
using System.Runtime.InteropServices;
public static class W {
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
  [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
  [DllImport("user32.dll")] public static extern void keybd_event(byte vk, byte scan, uint flags, UIntPtr extra);
  [DllImport("user32.dll")] public static extern uint MapVirtualKey(uint code, uint type);
  [StructLayout(LayoutKind.Sequential)] public struct RECT { public int L, T, R, B; }
}
"@
$vk = @{ 'F1' = 0x70; 'ENTER' = 0x0D; 'UP' = 0x26; 'DOWN' = 0x28; 'LEFT' = 0x25; 'RIGHT' = 0x27 }
function Press([string]$k, [int]$ms) {
  if ($vk.ContainsKey($k)) { $code = $vk[$k] } else { $code = [int][char]$k.ToUpper() }
  $sc = [W]::MapVirtualKey($code, 0)
  $ext = 0; if ($code -ge 0x25 -and $code -le 0x28) { $ext = 1 }
  [W]::keybd_event($code, $sc, $ext, [UIntPtr]::Zero)
  Start-Sleep -Milliseconds $ms
  [W]::keybd_event($code, $sc, $ext -bor 2, [UIntPtr]::Zero)
}
if ($TracePc) { $env:SH_TRACE_PC = "1" } else { Remove-Item Env:SH_TRACE_PC -ErrorAction SilentlyContinue }
$p = Start-Process -FilePath (Join-Path $root "build\main\bin\SonicHeroes.exe") -ArgumentList "`"$root\game`"" -PassThru
$start = Get-Date
$n = 0
foreach ($step in $Timeline.Split(';')) {
  $t, $what = $step.Split(':', 2)
  $wait = [double]$t - ((Get-Date) - $start).TotalSeconds
  if ($wait -gt 0) { Start-Sleep -Milliseconds ([int]($wait * 1000)) }
  $p.Refresh()
  if ($p.HasExited) { "exited: $($p.ExitCode)"; break }
  $h = $p.MainWindowHandle
  [W]::SetForegroundWindow($h) | Out-Null
  if ($what -eq 'cpu') {
    $c0 = $p.TotalProcessorTime.TotalSeconds; $t0 = Get-Date
    $th0 = @{}; foreach ($t in $p.Threads) { $th0[$t.Id] = $t.TotalProcessorTime.TotalSeconds }
    Start-Sleep -Seconds 5; $p.Refresh()
    $dt = ((Get-Date) - $t0).TotalSeconds
    $top = foreach ($t in $p.Threads) { if ($th0.ContainsKey($t.Id)) { [math]::Round(($t.TotalProcessorTime.TotalSeconds - $th0[$t.Id]) / $dt, 2) } }
    "t=$t cpu cores=$([math]::Round(($p.TotalProcessorTime.TotalSeconds - $c0) / $dt, 2)) top threads=$(($top | Sort-Object -Descending | Select-Object -First 4) -join ',')"
    continue
  }
  if ($what -eq 'shot') {
    Start-Sleep -Milliseconds 100
    $r = New-Object W+RECT
    [W]::GetWindowRect($h, [ref]$r) | Out-Null
    $bmp = New-Object System.Drawing.Bitmap ($r.R - $r.L), ($r.B - $r.T)
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $g.CopyFromScreen($r.L, $r.T, 0, 0, $bmp.Size)
    $out = Join-Path $root "build\drive$n.png"; $n++
    $bmp.Save($out); "t=$t saved $out"
  } else {
    foreach ($k in $what.Split(',')) { Press $k $Hold; Start-Sleep -Milliseconds 80 }
  }
}
if (-not $p.HasExited) { Stop-Process -Id $p.Id -Force }
Get-Content (Join-Path $root "build\main\bin\SonicHeroes.log") -Tail 6
