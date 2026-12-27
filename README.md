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

## Código

| Carpeta | Plugin |
|---|---|
| [`codigo/efectARDOPOLIS`](codigo/efectARDOPOLIS) | efectARDOPOLIS |
| [`codigo/autoTROLL`](codigo/autoTROLL) | autoTROLL |
| [`codigo/QMEE`](codigo/QMEE) | QUE MIERDA ESTOY ESCUCHANDO? |
| [`codigo/AhiSeEscuchaMejor`](codigo/AhiSeEscuchaMejor) | AHI SE ESCUCHA MEJOR? y su receptor para OBS |
| [`instalador`](instalador) | PACKARDO-Setup.exe |

Para compilar hacen falta CMake, Visual Studio Build Tools 2022 (C++) y JUCE 9.0.7 en `%USERPROFILE%\tools\JUCE`. Cada carpeta trae su `Tools\build.ps1`. El receptor necesita además el código de OBS 33.0.3; está explicado en su README.

Con los 4 compilados, `instalador\build.ps1` arma el setup y `instalador\test.ps1` lo prueba en una carpeta temporal.

## Licencia

Copyright (C) 2026 ARDOPOLIS (goico15).

El código de los 4 plugins y del instalador es software libre bajo la [GNU Affero General Public License v3.0](LICENSE) (AGPL-3.0-only), sin ninguna garantía. Podés usarlo, modificarlo y compartirlo; si lo compartís, tenés que dar también el código, con esta misma licencia.

- **Receptor de OBS** (`codigo/AhiSeEscuchaMejor/Receiver/obs/plugin.cpp`): GPL-2.0-or-later, compatible con lo anterior.
- **JUCE 9.0.7** se usa bajo AGPLv3. El resto de los componentes figura en el `THIRD_PARTY_NOTICES.md` de cada plugin.

**El arte no está incluido en esta licencia.** Los personajes y logos de las carpetas `Assets` son de sus dueños. autoTROLL usa Trollface, que tiene derechos de autor; QUE MIERDA ESTOY ESCUCHANDO? y AHI SE ESCUCHA MEJOR? muestran personas sacadas de imágenes y de un video. Para redistribuirlos hace falta su permiso o reemplazar esos dibujos.

VST es marca de Steinberg Media Technologies GmbH. FL Studio y OBS son de sus titulares.
