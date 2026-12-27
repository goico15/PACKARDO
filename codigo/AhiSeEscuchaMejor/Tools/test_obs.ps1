# Prueba la DLL con el libobs instalado, en tres combinaciones a la vez. No abre OBS ni toca su configuracion.
param([string]$Config = 'Release', [string]$Build = "$env:USERPROFILE\tools\build\AhiSeEscuchaMejor")
$obs = 'C:\Program Files\obs-studio\bin\64bit'
$env:Path = "$obs;$env:Path"
$dll = "$Build\$Config\ahi-se-escucha-mejor.dll"; $data = (Resolve-Path "$PSScriptRoot\..\Receiver\obs\data").Path
$bad = 0
$runs = foreach ($c in '48000 48000 512', '48000 44100 256', '44100 48000 1024') {
  $log = "$env:TEMP\asem_obs_$($c -replace ' ', '_').txt"
  $p = Start-Process "$Build\$Config\AsemObsTests.exe" "`"$dll`" `"$data`" $c" -WorkingDirectory $obs -PassThru -NoNewWindow -RedirectStandardOutput $log
  $null = $p.Handle; [pscustomobject]@{ P = $p; L = $log }
}
foreach ($r in $runs) {
  if (-not $r.P.WaitForExit(60000)) { $r.P.Kill(); '[FALLA] tiempo agotado'; $bad++ }
  Get-Content -Encoding utf8 $r.L; "exit $($r.P.ExitCode)"; if ($r.P.ExitCode -ne 0) { $bad++ }
}
"combinaciones OBS con fallas: $bad"
exit $bad
