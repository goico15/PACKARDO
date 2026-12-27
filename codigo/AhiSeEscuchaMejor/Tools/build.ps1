# Compila el VST3, el receptor de prueba y los tests. Uso: build.ps1 [-Config Release]
param([string]$Config = 'Release', [string[]]$Targets = @("AhiSeEscuchaMejor_VST3", "AsemTests", "AsemTestReceiver", "ahi-se-escucha-mejor", "AsemObsTests"), [string]$Build = "$env:USERPROFILE\tools\build\AhiSeEscuchaMejor")
$t = Get-Date
# MSBuild no detecta los cambios en .h con estas rutas largas: se recompila siempre todo el codigo propio.
foreach ($d in 'Core', 'Sender', 'Receiver', 'Tests') { Get-ChildItem "$PSScriptRoot\..\$d" -Recurse -File -Filter *.cpp | ForEach-Object { $_.LastWriteTime = Get-Date } }
if (-not (Test-Path "$Build\AhiSeEscuchaMejor.sln")) { cmake -S "$PSScriptRoot\.." -B $Build -G 'Visual Studio 17 2022' -A x64 | Select-Object -Last 3 }
$log = cmake --build $Build --config $Config --target $Targets --parallel 2 -- /p:CL_MPCount=5 /v:m
$code = $LASTEXITCODE
$log | Select-String ' error |: error|warning C|LNK' | Select-Object -Unique -First 25 | ForEach-Object { $_.Line -replace '^.*\\AhiSeEscuchaMejor\\(?=(Core|Sender|Tests|Receiver)\\)', '' -replace '\[C:.*$', '' }
"build exit: $code, $([int]((Get-Date)-$t).TotalSeconds) s"
exit $code
