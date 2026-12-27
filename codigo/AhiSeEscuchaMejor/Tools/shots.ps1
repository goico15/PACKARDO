# Compila solo las pruebas y saca capturas de la interfaz.
param([string]$Out = "$PSScriptRoot\..\..\capturas")
& "$PSScriptRoot\build.ps1" -Targets 'AsemTests', 'AhiSeEscuchaMejor_VST3'; if ($LASTEXITCODE -ne 0) { exit 1 }
$b = "$env:USERPROFILE\tools\build\AhiSeEscuchaMejor"
& "$b\AsemTests_artefacts\Release\AsemTests.exe" host "$b\AhiSeEscuchaMejor_artefacts\Release\VST3\AHI SE ESCUCHA MEJOR.vst3" (Resolve-Path $Out).Path
