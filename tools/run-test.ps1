# Runs the game for N seconds, prints the log tail and symbolizes a native crash if one happened.
param([int]$Seconds = 15, [int]$Tail = 40, [switch]$TracePc)
if ($TracePc) { $env:SH_TRACE_PC = "1" } else { Remove-Item Env:SH_TRACE_PC -ErrorAction SilentlyContinue }
$root = Split-Path -Parent $PSScriptRoot
$exe = Join-Path $root "build\main\bin\SonicHeroes.exe"
$log = Join-Path $root "build\main\bin\SonicHeroes.log"
$p = Start-Process -FilePath $exe -ArgumentList "`"$root\game`"" -PassThru
$null = $p.WaitForExit($Seconds * 1000)
$alive = -not $p.HasExited
if ($alive) { Stop-Process -Id $p.Id -Force }
"alive=$alive exit=$($p.ExitCode)"
Get-Content $log -Tail $Tail
$m = Select-String -Path $log -Pattern "exe\+0x([0-9A-F]+)" | Select-Object -First 1
if ($m) {
    $addr = "0x{0:X}" -f (0x140000000 + [Convert]::ToInt64($m.Matches.Groups[1].Value, 16))
    & "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Tools\Llvm\x64\bin\llvm-symbolizer.exe" --obj=$exe $addr
}
