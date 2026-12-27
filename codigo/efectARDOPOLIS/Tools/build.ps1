# Compila el plugin y las pruebas, y corre todas las pruebas. Uso: build.ps1 <carpeta para capturas>
param([Parameter(Mandatory)][string]$Out)
$env:Path = [Environment]::GetEnvironmentVariable('Path','Machine') + ';' + [Environment]::GetEnvironmentVariable('Path','User')
$b = "$env:USERPROFILE\tools\build\efectARDOPOLIS"; $t = Get-Date
# Recompila siempre todo el codigo propio: nunca quedan piezas viejas mezcladas.
Get-ChildItem "$PSScriptRoot\..\Source", "$PSScriptRoot\..\Tests" -File | ForEach-Object { $_.LastWriteTime = Get-Date }
New-Item -ItemType Directory -Force $Out | Out-Null
if (-not (Test-Path "$b\CMakeCache.txt")) { cmake -S "$PSScriptRoot\.." -B $b -G 'Visual Studio 17 2022' -A x64 | Select-Object -Last 3 }
$log = cmake --build $b --config Release --target efectARDOPOLIS_VST3 ArdoTests --parallel 2 -- /p:CL_MPCount=5 /v:m
$code = $LASTEXITCODE
$log | Select-String 'error|warning C' | Select-Object -Unique -First 25
"build exit: $code, $([int]((Get-Date)-$t).TotalSeconds) s"
if ($code -ne 0) { exit 1 }
$t = Get-Date
& "$b\ArdoTests_artefacts\Release\ArdoTests.exe" $Out "$b\efectARDOPOLIS_artefacts\Release\VST3\efectARDOPOLIS.vst3"
"tests exit: $LASTEXITCODE, $([int]((Get-Date)-$t).TotalSeconds) s"
