# Pipeline seed sweep: plays the menus and every stage on a hidden desktop and merges the pipeline
# configs each run used into dist\SonicHeroes\initial_pipeline_cache.db (the list the game
# precompiles at boot, so a first launch doesn't pop in models while shaders compile).
# Copy the result to assets\pipelines\ so tools\package.ps1 ships it.
#
#   powershell -File tools\pipeline_seed_sweep.ps1 [-Stages 2,3] [-Teams 0] [-Seconds 45] [-NoMenus] [-NoExtraTeams]
#
# Never runs while the game is open (stops and says so). Only the shader/pipeline caches in
# %APPDATA%\Sonic Heroes are deleted between runs (each run starts cold), nothing else.
param(
  [int[]]$Stages = @(2..24 + 26..35),
  [int[]]$Teams = @(0),
  [int[]]$ExtraTeamStages = @(2, 4),  # stages also played with the other three teams
  [int]$Seconds = 45,
  [switch]$NoMenus,
  [switch]$NoExtraTeams,
  [string]$Out = ""
)
$root = Split-Path -Parent $PSScriptRoot
$dist = Join-Path $root "dist\SonicHeroes"
if ($NoExtraTeams) { $ExtraTeamStages = @() }
if (-not $Out) { $Out = Join-Path $dist "initial_pipeline_cache.db" }
$cache = Join-Path $env:APPDATA "Sonic Heroes"
$merge = Join-Path $PSScriptRoot "pipeline_seed_merge.py"
. (Join-Path $PSScriptRoot "hidden-desktop.ps1")

function Test-GameOpen { [bool](Get-Process SonicHeroes, debugHeroes -ErrorAction SilentlyContinue) }
function Clear-ShaderCaches { Remove-Item (Join-Path $cache "pipeline_cache.db*"), (Join-Path $cache "dawn_cache.db*") -ErrorAction SilentlyContinue }

# Jump every 1.3 s while the stick holds forward: walks past small obstacles, triggers homing.
function Get-JumpScript([double]$from, [double]$to) {
  $items = @(); for ($t = $from; $t -lt $to; $t += 1.3) { $items += ("{0:N1}:A" -f $t).Replace(',', '.') }; $items -join ";"
}

function Invoke-SeedRun([string]$exe, [string]$arguments, [int]$offset, [hashtable]$envs, [int]$secs) {
  if (Test-GameOpen) { Write-Host "juego abierto: barrido parado"; return $false }
  Clear-ShaderCaches
  $env:SH_MUTE = "1"
  foreach ($k in $envs.Keys) { Set-Item "Env:$k" $envs[$k] }
  $p = Start-GameHidden (Join-Path $dist $exe) $arguments
  $start = Get-Date
  while (((Get-Date) - $start).TotalSeconds -lt $secs) { Start-Sleep -Milliseconds 500; $p.Refresh(); if ($p.HasExited) { break } }
  if (-not $p.HasExited) { Stop-Process -Id $p.Id -Force; $p.WaitForExit(5000) | Out-Null }
  foreach ($k in $envs.Keys + @("SH_MUTE")) { Remove-Item "Env:$k" -ErrorAction SilentlyContinue }
  Start-Sleep -Milliseconds 500
  $db = Join-Path $cache "pipeline_cache.db"
  if (Test-Path $db) {
    # Copy out of %APPDATA% first: Microsoft Store Python sees a virtualized AppData and misses it.
    $tmp = Join-Path $root "build\seed_tmp"; New-Item -ItemType Directory -Force $tmp | Out-Null
    foreach ($ext in "", "-wal", "-shm") { if (Test-Path "$db$ext") { Copy-Item "$db$ext" (Join-Path $tmp "run.db$ext") -Force } }
    & python -I $merge $Out ("{0}:{1}" -f (Join-Path $tmp "run.db"), $offset) | Write-Host
    Remove-Item (Join-Path $tmp "run.db*") -ErrorAction SilentlyContinue
  } else { Write-Host "  sin pipeline_cache.db ($exe $arguments)" }
  Clear-ShaderCaches
  return $true
}

# 1) Menus: title, main menu, story, team select, each team's first stage start.
if (-not $NoMenus) {
  foreach ($team in 0..3) {
    $moves = @(); for ($i = 0; $i -lt $team; $i++) { $moves += ("{0}:>" -f (31 + $i)) }
    $pad = "5:S;7:S;9:S;12:S;15:A;18:A;21:A;24:A;27:A;30:A;" + (($moves + @("34:A", "36:A", "38:S", "40:A", "42:S", "44:A")) -join ";")
    Write-Host "menus + equipo $team"
    if (-not (Invoke-SeedRun "SonicHeroes.exe" "" 0 @{ SH_AUTOINPUT = $pad } 55)) { exit 1 }
  }
}

# 2) Stages through debugHeroes (--team/--stage boot straight into play), then the results screen.
$runs = @()
foreach ($s in $Stages) { foreach ($t in $Teams) { $runs += , @($t, $s) } }
foreach ($s in $ExtraTeamStages) { foreach ($t in 0..3) { if ($Teams -notcontains $t) { $runs += , @($t, $s) } } }
$n = 0
foreach ($r in $runs) {
  $n++; $t, $s = $r
  Write-Host ("[{0}/{1}] equipo {2} fase {3}" -f $n, $runs.Count, $t, $s)
  $envs = @{
    SH_AUTOSTICK        = "6:{0}:0:110" -f ($Seconds - 14)
    SH_AUTOINPUT        = Get-JumpScript 7 ($Seconds - 14)
    SH_DBG_EXIT_FRAMES  = "{0}" -f (($Seconds - 16) * 60)
  }
  if (-not (Invoke-SeedRun "debugHeroes.exe" ("--team {0} --stage {1}" -f $t, $s) (100000 + 1000 * $s) $envs $Seconds)) { exit 1 }
}
Write-Host "listo: $Out"
