# Instala, reinstala y desinstala en una carpeta temporal. No toca los plugins reales.
param([string]$Work = "$env:TEMP\packardo")
$exe = "$Work\prueba.exe"; $d = "$Work\destino"; $p = "$Work\p"; $bad = 0
if (Test-Path $d) { Remove-Item -Recurse -Force $d }
function Run([string]$a) { $x = Start-Process $exe $a -PassThru; $null = $x.Handle; if (-not $x.WaitForExit(40000)) { $x.Kill(); return 99 }; $x.ExitCode }
function Check($ok, $t) { if ($ok) { "[OK]    $t" } else { "[FALLA] $t"; $script:bad++ } }
function Same { foreach ($f in Get-ChildItem $p -Recurse -File | Where-Object Name -ne 'hashes.txt') { $r = $f.FullName.Substring($p.Length + 1); $t = if ($r -like 'ahi-se-*') { "$d\obs-plugins\$r" } else { "$d\VST3\$r" }; if (-not (Test-Path $t) -or (Get-FileHash $t).Hash -ne (Get-FileHash $f.FullName).Hash) { return $false } }; $true }
New-Item -ItemType Directory "$d\VST3\OtroPlugin.vst3" | Out-Null; Set-Content "$d\VST3\OtroPlugin.vst3\x.txt" 'ajeno'
Check ((Run "/S `"/dest:$d`"") -eq 0) 'Instalacion silenciosa'
Check (Same) 'Los 4 VST3 y el receptor quedaron identicos'
Set-Content "$d\VST3\autoTROLL.vst3\Contents\x86_64-win\viejo.txt" 'resto'; Set-Content "$d\VST3\autoTROLL.vst3\Contents\x86_64-win\autoTROLL.vst3" 'version vieja'
Check ((Run "/S `"/dest:$d`"") -eq 0 -and (Same) -and -not (Test-Path "$d\VST3\autoTROLL.vst3\Contents\x86_64-win\viejo.txt")) 'Reinstalar encima reemplaza la version vieja'
$lock = [IO.File]::Open("$d\VST3\autoTROLL.vst3\Contents\x86_64-win\autoTROLL.vst3", 'Open', 'Read', 'None')
$code = Run "/S `"/dest:$d`""; $lock.Close()
Check ($code -eq 2 -and (Same) -and -not (Test-Path "$d\VST3\packardo-*")) 'Archivo en uso: avisa error, conserva lo que habia y no deja restos'
Check ((Run "/uninstall /S `"/dest:$d`"") -eq 0) 'Desinstalacion'
Check ((Test-Path "$d\VST3\OtroPlugin.vst3\x.txt") -and @(Get-ChildItem "$d\VST3").Count -eq 1 -and @(Get-ChildItem "$d\obs-plugins").Count -eq 0 -and -not (Test-Path "$d\PACKARDO")) 'Quita solo lo suyo; otros plugins intactos'
"fallas: $bad"; exit $bad
