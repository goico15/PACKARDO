# Genera obs.lib a partir del obs.dll instalado (OBS no trae biblioteca de importacion).
param([string]$ObsBin = 'C:\Program Files\obs-studio\bin\64bit', [string]$Out = "$env:USERPROFILE\tools\build\obs-33.0.3-lib")
$ErrorActionPreference = 'Stop'
$bin = Split-Path (Get-ChildItem 'C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Tools\MSVC\*\bin\Hostx64\x64\dumpbin.exe' | Select-Object -Last 1).FullName
New-Item -ItemType Directory -Force $Out | Out-Null
$names = & "$bin\dumpbin.exe" /exports "$ObsBin\obs.dll" | ForEach-Object { if ($_ -match '^\s+\d+\s+[0-9A-F]+\s+[0-9A-F]{8}\s+([A-Za-z_]\w*)') { $Matches[1] } }
@('LIBRARY obs', 'EXPORTS') + $names | Set-Content -Encoding ascii "$Out\obs.def"
& "$bin\lib.exe" /nologo "/def:$Out\obs.def" /machine:x64 "/out:$Out\obs.lib" | Out-Null
"obs.lib: $($names.Count) funciones de OBS $((Get-Item "$ObsBin\obs.dll").VersionInfo.ProductVersion)"
