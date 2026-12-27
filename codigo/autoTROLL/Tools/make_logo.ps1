# Recorta el titulo del concepto aprobado y deja transparente el papel. Uso: make_logo.ps1 <concepto.png> <salida.png>
param([string]$In, [string]$Out)
ffmpeg -v error -y -i $In -vf "crop=690:146:450:14,format=rgba,geq=r='if(gt(r(X,Y)-g(X,Y),70),201,23)':g='if(gt(r(X,Y)-g(X,Y),70),52,24)':b='if(gt(r(X,Y)-g(X,Y),70),53,32)':a='if(gt(r(X,Y)-g(X,Y),70),255,clip((150-r(X,Y))*4,0,255))'" -frames:v 1 $Out
