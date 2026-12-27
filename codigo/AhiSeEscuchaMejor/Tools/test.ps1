# Corre los grupos independientes a la vez y despues los que miden tiempo real.
param([string]$Config = 'Release', [string]$Build = "$env:USERPROFILE\tools\build\AhiSeEscuchaMejor", [string]$Shots = "$PSScriptRoot\..\..\capturas")
$exe = "$Build\AsemTests_artefacts\$Config\AsemTests.exe"
$vst = "$Build\AhiSeEscuchaMejor_artefacts\$Config\VST3\AHI SE ESCUCHA MEJOR.vst3"
New-Item -ItemType Directory -Force $Shots | Out-Null
$Shots = (Resolve-Path $Shots).Path
$bad = 0
function Invoke-Group([string[]]$Names) {
  $jobs = foreach ($n in $Names) {
    $a = if ($n -eq 'host') { "host `"$vst`" `"$Shots`"" } else { $n }
    $p = Start-Process $exe $a -PassThru -NoNewWindow -RedirectStandardOutput "$env:TEMP\asem_$n.txt"
    $null = $p.Handle; [pscustomobject]@{ N = $n; P = $p }
  }
  foreach ($j in $jobs) {
    if (-not $j.P.WaitForExit(90000)) { $j.P.Kill(); "[FALLA] $($j.N): tiempo agotado"; $script:bad++ }
    "== $($j.N) (exit $($j.P.ExitCode))"; Get-Content "$env:TEMP\asem_$($j.N).txt"
    if ($j.P.ExitCode -ne 0) { $script:bad++ }
  }
}
Invoke-Group 'unit', 'audio', 'faults', 'ui', 'host'
Invoke-Group 'transport'   # solo: mide demora y cortes en tiempo real
# Receptor en otro proceso, como OBS.
$rxLog = "$env:TEMP\asem_rx.txt"
$rx = Start-Process "$Build\$Config\AsemTestReceiver.exe" 14 -PassThru -NoNewWindow -RedirectStandardOutput $rxLog
Start-Sleep 1
$line = Get-Content $rxLog | Select-String 'OBS (\w{4})-(\w{4})' | Select-Object -First 1
if ($line) { & $exe peer ($line.Matches[0].Groups[1].Value + $line.Matches[0].Groups[2].Value); if ($LASTEXITCODE -ne 0) { $bad++ } } else { '[FALLA] el receptor no arranco'; $bad++ }
if (-not $rx.WaitForExit(20000)) { $rx.Kill() }
Get-Content $rxLog | Select-String CONECTADO | Select-Object -Last 2 | ForEach-Object Line
"grupos con fallas: $bad"
exit $bad
