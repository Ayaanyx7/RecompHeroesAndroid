# Measures SonicHeroes.exe CPU usage (cores) per scene window while driving it with SH_AUTOINPUT.
#   -Pad "13:S;15:S;19:A"      pad timeline
#   -Windows "40:48,130:140"   start:end seconds windows to average
param([string]$Pad = "", [string]$Windows = "", [int]$Duration = 60, [switch]$Hidden)
$root = Split-Path -Parent $PSScriptRoot
$env:SH_AUTOINPUT = $Pad
$env:SH_MUTE = "1"
Remove-Item Env:SH_TRACE_PC -ErrorAction SilentlyContinue
Remove-Item Env:SH_PROFILE -ErrorAction SilentlyContinue
if ($Hidden) { . (Join-Path $PSScriptRoot "hidden-desktop.ps1"); $p = Start-GameHidden (Join-Path $root "build\main\bin\SonicHeroes.exe") "`"$root\game`"" }
else { $p = Start-Process -FilePath (Join-Path $root "build\main\bin\SonicHeroes.exe") -ArgumentList "`"$root\game`"" -PassThru }
$start = Get-Date
foreach ($w in $Windows.Split(',')) {
  $a, $b = $w.Split(':') | ForEach-Object { [double]$_ }
  $wait = $a - ((Get-Date) - $start).TotalSeconds
  if ($wait -gt 0) { Start-Sleep -Milliseconds ([int]($wait * 1000)) }
  $p.Refresh(); if ($p.HasExited) { "exited"; break }
  $c0 = $p.TotalProcessorTime.TotalSeconds; $t0 = Get-Date
  # GPU 3D engine utilization of this process, sampled once per second over the window.
  $n = [math]::Max(1, [int]($b - $a) - 1)
  $gpu = 0.0
  try {
    $s = Get-Counter "\GPU Engine(pid_$($p.Id)_*engtype_3D)\Utilization Percentage" -SampleInterval 1 -MaxSamples $n -ErrorAction Stop
    $gpu = ($s | ForEach-Object { ($_.CounterSamples | Measure-Object CookedValue -Sum).Sum } | Measure-Object -Average).Average
  } catch { $gpu = -1 }
  $rest = ($b - $a) - ((Get-Date) - $t0).TotalSeconds
  if ($rest -gt 0) { Start-Sleep -Milliseconds ([int]($rest * 1000)) }
  $p.Refresh(); $c1 = $p.TotalProcessorTime.TotalSeconds; $t1 = Get-Date
  $cores = ($c1 - $c0) / ($t1 - $t0).TotalSeconds
  "{0}s-{1}s: {2:N2} cores, gpu3d={5:N1}%, threads={3}, ws={4:N0} MB" -f $a, $b, $cores, $p.Threads.Count, ($p.WorkingSet64 / 1MB), $gpu
}
$wait = $Duration - ((Get-Date) - $start).TotalSeconds
if ($wait -gt 0) { Start-Sleep -Milliseconds ([int]($wait * 1000)) }
if (-not $p.HasExited) { Stop-Process -Id $p.Id -Force }
Remove-Item Env:SH_AUTOINPUT, Env:SH_MUTE -ErrorAction SilentlyContinue
