# Runs the game with in-game automated pad input (SH_AUTOINPUT) and captures the window with
# PrintWindow, without stealing focus or sending host key presses.
#   -Pad "13:S;15:S;19:A"   pad timeline (seconds: buttons A B X Y S Z L R U D < >)
#   -Shots "60,70"            capture times in seconds -> build\auto<N>.png
#   -Duration 80              kill the game after this many seconds
#   -TracePc                  per-second PC/fps/idle trace in the log
param([string]$Pad = "", [string]$Shots = "", [double]$BurstAt = 0, [int]$BurstCount = 0, [int]$BurstMs = 50, [int]$Duration = 60, [switch]$TracePc, [string]$Profile = "", [switch]$Hidden)
$root = Split-Path -Parent $PSScriptRoot
Add-Type -AssemblyName System.Drawing
Add-Type @"
using System;
using System.Runtime.InteropServices;
public static class PW {
  [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h, IntPtr hdc, uint flags);
  [DllImport("user32.dll")] public static extern bool GetClientRect(IntPtr h, out RECT r);
  [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
  [StructLayout(LayoutKind.Sequential)] public struct RECT { public int L, T, R, B; }
}
"@
[PW]::SetProcessDPIAware() | Out-Null
$env:SH_AUTOINPUT = $Pad
$env:SH_MUTE = "1"
if ($TracePc) { $env:SH_TRACE_PC = "1" } else { Remove-Item Env:SH_TRACE_PC -ErrorAction SilentlyContinue }
if ($Profile) { $env:SH_PROFILE = $Profile } else { Remove-Item Env:SH_PROFILE -ErrorAction SilentlyContinue }
if ($Hidden) { . (Join-Path $PSScriptRoot "hidden-desktop.ps1"); $p = Start-GameHidden (Join-Path $root "build\main\bin\SonicHeroes.exe") "`"$root\game`"" }
else { $p = Start-Process -FilePath (Join-Path $root "build\main\bin\SonicHeroes.exe") -ArgumentList "`"$root\game`"" -PassThru }
$start = Get-Date
$n = 0
$times = @()
if ($Shots) { $times = $Shots.Split(',') | ForEach-Object { [double]$_ } }
for ($i = 0; $i -lt $BurstCount; $i++) { $times += $BurstAt + $i * $BurstMs / 1000.0 }
$times = $times | Sort-Object
foreach ($t in $times) {
  $wait = $t - ((Get-Date) - $start).TotalSeconds
  if ($wait -gt 0) { Start-Sleep -Milliseconds ([int]($wait * 1000)) }
  $p.Refresh()
  if ($p.HasExited) { "exited: $($p.ExitCode)"; break }
  $h = $p.MainWindowHandle
  $r = New-Object PW+RECT
  [PW]::GetClientRect($h, [ref]$r) | Out-Null
  $bmp = New-Object System.Drawing.Bitmap ([math]::Max($r.R, 1)), ([math]::Max($r.B, 1))
  $g = [System.Drawing.Graphics]::FromImage($bmp)
  $hdc = $g.GetHdc()
  [PW]::PrintWindow($h, $hdc, 3) | Out-Null  # PW_CLIENTONLY | PW_RENDERFULLCONTENT
  $g.ReleaseHdc($hdc)
  $out = Join-Path $root "build\auto$n.png"; $n++
  $bmp.Save($out); "t={0:N3} real={1:N3} saved {2}" -f $t, ((Get-Date) - $start).TotalSeconds, $out
}
$wait = $Duration - ((Get-Date) - $start).TotalSeconds
if ($wait -gt 0) { Start-Sleep -Milliseconds ([int]($wait * 1000)) }
if (-not $p.HasExited) { Stop-Process -Id $p.Id -Force }
Remove-Item Env:SH_AUTOINPUT, Env:SH_MUTE -ErrorAction SilentlyContinue
