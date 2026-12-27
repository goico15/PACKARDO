# PACKARDO

Instalador de 4 plugins VST3 para FL Studio en Windows de 64 bits.

| Plugin | Versión | Qué hace |
|---|---|---|
| efectARDOPOLIS | 0.3.0 | Efectos |
| autoTROLL | 0.1.0 | Afina la voz en tiempo real y agrega vibrato |
| QUE MIERDA ESTOY ESCUCHANDO? | 0.1.0 | Dice tonalidad, BPM y acorde de lo que suena |
| AHI SE ESCUCHA MEJOR? | 0.1.0 | Manda el audio de FL Studio a OBS (incluye el receptor para OBS 33) |

## Instalar

1. Descargá [`PACKARDO-Setup.exe`](PACKARDO-Setup.exe) con el botón **Download raw file**.
2. Cerrá FL Studio y OBS.
3. Abrilo, elegí los plugins y tocá **INSTALAR**. Windows pide permiso de administrador.
4. En FL Studio: *Options > Manage plugins > Find installed plugins*.

El instalador no está firmado, así que Windows puede mostrar "Windows protegió su PC". Si lo bajaste de este repo: *Más información > Ejecutar de todas formas*.

Para quitarlos: *Configuración > Aplicaciones > PACKARDO*.

## Dónde instala

- VST3: `C:\Program Files\Common Files\VST3`
- Receptor de OBS: `C:\ProgramData\obs-studio\plugins`
- Desinstalador: `C:\Program Files\PACKARDO`

## Rehacer el instalador

`instalador\build.ps1 -ObsData <carpeta data del receptor>` junta los Release compilados y `instalador\test.ps1` lo prueba en una carpeta temporal.

## Antes de compartirlo con otras personas

- JUCE 9.0.7 es AGPLv3 o comercial: distribuir los plugins exige cumplir una de las dos.
- El receptor de OBS enlaza con libobs (GPLv2 o posterior): hay que ofrecer su código fuente.
- El arte de los personajes deriva de imágenes y videos aportados: verificá los permisos.
- VST es marca de Steinberg Media Technologies GmbH. FL Studio y OBS son de sus titulares.
