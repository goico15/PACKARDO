# Compila el plugin y las pruebas, y corre los grupos de pruebas en paralelo. Uso: build.ps1 <carpeta para capturas>
param([Parameter(Mandatory)][string]$Out)
$env:Path = [Environment]::GetEnvironmentVariable('Path','Machine') + ';' + [Environment]::GetEnvironmentVariable('Path','User')
$b = "$env:USERPROFILE\tools\build\QMEE"; $t = Get-Date
# Recompila siempre todo el codigo propio: nunca quedan piezas viejas mezcladas.
Get-ChildItem "$PSScriptRoot\..\Source", "$PSScriptRoot\..\Tests" -File -Recurse | ForEach-Object { $_.LastWriteTime = Get-Date }
New-Item -ItemType Directory -Force $Out | Out-Null; $Out = (Resolve-Path $Out).Path
if (-not (Test-Path "$b\CMakeCache.txt")) { cmake -S "$PSScriptRoot\.." -B $b -G 'Visual Studio 17 2022' -A x64 | Select-Object -Last 3 }
$log = cmake --build $b --config Release --target QMEE_VST3 QmeeTests --parallel 2 -- /p:CL_MPCount=5 /v:m
$code = $LASTEXITCODE
$log | Select-String 'error|warning C' | Select-Object -Unique -First 25
"build exit: $code, $([int]((Get-Date)-$t).TotalSeconds) s"
if ($code -ne 0) { exit 1 }
$t = Get-Date; $bad = 0; $exe = "$b\QmeeTests_artefacts\Release\QmeeTests.exe"; $vst = "$b\QMEE_artefacts\Release\VST3\QUE MIERDA ESTOY ESCUCHANDO.vst3"
$run = foreach ($g in 'key44','key48','loops1','loops2','key','file','robusto44','robusto48','tempo','tempo44','tempo48','ui','audio','manual','vst3') {
    while (@($all | Where-Object { -not $_.HasExited }).Count -ge 8) { Start-Sleep -Milliseconds 100 }      # hasta 8 a la vez
    $p = Start-Process $exe -ArgumentList $g, "`"$Out`"", "`"$vst`"" -NoNewWindow -PassThru -RedirectStandardOutput "$Out\log_$g.txt" -RedirectStandardError "$Out\err_$g.txt"
    $null = $p.Handle; [array]$all += $p; [pscustomobject]@{ g = $g; p = $p } }
foreach ($r in $run) { $r.p.WaitForExit(); "== $($r.g) ($([int]($r.p.ExitTime - $r.p.StartTime).TotalSeconds) s)"; Get-Content "$Out\log_$($r.g).txt" -Encoding utf8; if ($r.p.ExitCode -ne 0) { $bad++; "exit $($r.p.ExitCode)" }; Remove-Item "$Out\log_$($r.g).txt", "$Out\err_$($r.g).txt" }
# La CPU se mide sola, sin las otras pruebas compitiendo.
"== cpu"; & $exe cpu $Out $vst; if ($LASTEXITCODE -ne 0) { $bad++ }
"grupos con fallas: $bad, $([int]((Get-Date)-$t).TotalSeconds) s"; exit $bad
