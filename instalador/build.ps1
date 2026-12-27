# Arma PACKARDO-Setup.exe con los Release ya compilados. Usa el csc.exe que trae Windows.
param([string]$Tools = "$env:USERPROFILE\tools\build", [string]$ObsData = "$PSScriptRoot\..\codigo\AhiSeEscuchaMejor\Receiver\obs\data", [string]$Work = "$env:TEMP\packardo", [string]$Out = "$PSScriptRoot\..\PACKARDO-Setup.exe")
$ErrorActionPreference = 'Stop'
$Out = [IO.Path]::GetFullPath($Out)
if (Test-Path $Work) { Remove-Item -Recurse -Force $Work }
$p = "$Work\p"; New-Item -ItemType Directory $p | Out-Null
$vst = [ordered]@{ 'efectARDOPOLIS' = 'efectARDOPOLIS'; 'autoTROLL' = 'autoTROLL'; 'QMEE' = 'QUE MIERDA ESTOY ESCUCHANDO'; 'AhiSeEscuchaMejor' = 'AHI SE ESCUCHA MEJOR' }
foreach ($k in $vst.Keys) { Copy-Item -Recurse "$Tools\$k\${k}_artefacts\Release\VST3\$($vst[$k]).vst3" $p }
New-Item -ItemType Directory "$p\ahi-se-escucha-mejor" | Out-Null
Copy-Item "$Tools\AhiSeEscuchaMejor\Release\ahi-se-escucha-mejor.dll" "$p\ahi-se-escucha-mejor"
Copy-Item -Recurse $ObsData "$p\ahi-se-escucha-mejor\data"
$lines = Get-ChildItem $p -Recurse -File | ForEach-Object { (Get-FileHash $_.FullName).Hash.ToLower() + '  ' + $_.FullName.Substring($p.Length + 1).Replace('\', '/') }
[IO.File]::WriteAllLines("$p\hashes.txt", [string[]]$lines)
Push-Location $p; & C:\Windows\System32\tar.exe -a -cf "$Work\payload.zip" *; Pop-Location
$net = 'C:\Windows\Microsoft.NET\Framework64\v4.0.30319'
function Build-Setup($level, $to) {
  $m = "$Work\$level.manifest"
  [IO.File]::WriteAllText($m, "<?xml version=`"1.0`" encoding=`"utf-8`"?><assembly manifestVersion=`"1.0`" xmlns=`"urn:schemas-microsoft-com:asm.v1`"><trustInfo xmlns=`"urn:schemas-microsoft-com:asm.v3`"><security><requestedPrivileges><requestedExecutionLevel level=`"$level`" uiAccess=`"false`"/></requestedPrivileges></security></trustInfo><application xmlns=`"urn:schemas-microsoft-com:asm.v3`"><windowsSettings><dpiAware xmlns=`"http://schemas.microsoft.com/SMI/2005/WindowsSettings`">true</dpiAware></windowsSettings></application></assembly>")
  & "$net\csc.exe" /nologo /target:winexe /platform:x64 /optimize+ "/out:$to" "/win32manifest:$m" "/resource:$Work\payload.zip,payload.zip" "/r:$net\System.IO.Compression.dll" /r:System.Windows.Forms.dll /r:System.Drawing.dll "$PSScriptRoot\Setup.cs"
  if ($LASTEXITCODE -ne 0) { throw 'csc fallo' }
}
Build-Setup requireAdministrator $Out
Build-Setup asInvoker "$Work\prueba.exe" # mismo codigo sin pedir permisos, para test.ps1
"$Out  $([math]::Round((Get-Item $Out).Length / 1MB, 1)) MB  SHA256 $((Get-FileHash $Out).Hash.ToLower())"
