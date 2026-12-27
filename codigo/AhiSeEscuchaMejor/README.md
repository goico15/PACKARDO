# AHI SE ESCUCHA MEJOR?

VST3 x64 para FL Studio que envía una copia del audio de un canal (o del Master) a OBS en la misma PC, sin tocar la salida del DAW.

## Estado: 0.1.0, en desarrollo

| Fase | Estado |
|---|---|
| 0. Herramientas | Hecha: MSVC 2022 17.14, CMake 4.5.2, JUCE 9.0.7, OBS 33.0.3, FL Studio 2024 |
| 1. VST3 passthrough, medidores, gain | Hecha y probada (sin FL Studio todavía) |
| 2. Transporte local emisor/receptor | Hecha y probada con receptor de consola |
| 3. Fuente de OBS | Hecha y probada con el libobs 33.0.3 instalado, hasta la salida del mixer. Falta probar en la ventana de OBS con FL Studio |
| 4. Grabar WAV, monitor | Pendiente (los botones no se muestran hasta que funcionen) |
| 5. Diseño A, modo Performance | Diseño A hecho, con tipografía pixel propia (`Tools/make_font.py`). Falta el modo Performance |
| 6. QA en FL + OBS, paquete | Pendiente |

## Compilar y probar

    Tools\make_obs_lib.ps1   # una vez, antes de configurar: genera obs.lib desde tu obs.dll
    Tools\build.ps1
    Tools\test.ps1           # VST3 y transporte
    Tools\test_obs.ps1       # DLL contra el libobs instalado

La fuente de OBS usa los encabezados del tag oficial 33.0.3 en `%USERPROFILE%\tools\obs-studio-33.0.3`.

El build queda en `%USERPROFILE%\tools\build\AhiSeEscuchaMejor`.

## Cómo funciona

- `Core/`: C++20 y Win32, sin JUCE. Protocolo, cola SPSC, named pipe, buffer con compensación de deriva.
- `Sender/`: el VST3. El hilo de audio solo copia a una cola preasignada; un worker hace el envío.
- `Receiver/obs/`: la fuente de audio para OBS.
- `Receiver/TestReceiver.cpp`: receptor de consola para probar sin OBS.

Cada receptor abre un named pipe con un código de 8 caracteres. Solo acepta al mismo usuario de Windows, rechaza conexiones remotas y atiende una sesión a la vez.

## Decisiones

- **SENDING** aparece solo si el receptor confirma que consumió audio. Un pipe abierto no alcanza.
- **Demora** es una medición: desde que el VST recibe la muestra hasta que el receptor la entrega. No incluye lo que agregue OBS.
- **BUFFER** es la demora objetivo del transporte (10 a 100 ms) y se aplica al conectar. No cambia ASIO. Si el host entrega a ráfagas, el receptor suma margen solo.
- La deriva de reloj se corrige variando la velocidad de la copia hasta ±0,2 % (unos 3,5 cents).
- Abrir un proyecto nunca conecta. El receptor elegido no se guarda.
- Bypass y render offline no envían; el audio del DAW sigue igual.
- Audio mono se envía duplicado en L y R.

## Instalar

- VST3: copiar `AHI SE ESCUCHA MEJOR.vst3` a `C:\Program Files\Common Files\VST3`.
- OBS 33: copiar la carpeta `ahi-se-escucha-mejor` a `C:\ProgramData\obs-studio\plugins`.

## Usar

1. En OBS: Fuentes > + > **AHI SE ESCUCHA MEJOR? Receiver**. Las propiedades muestran un código, por ejemplo `OBS 91F7-AEE2`.
2. En FL Studio: insertar el plugin, elegir ese código en DESTINATION y tocar CONNECT.
3. En OBS, no captures además la salida de FL con Audio de escritorio, o se va a escuchar doble.

El código se guarda con la escena de OBS, así que no cambia al reiniciar.

## Demora medida

Impulsos desde el VST hasta la salida del mixer de libobs, con BUFFER en 25 ms y sin otras fuentes:

| OBS | Host | Media | Máxima |
|---|---|---|---|
| 48 kHz | 48 kHz / 512 | 40,7 ms | 49,7 ms |
| 48 kHz | 44,1 kHz / 256 | 40,2 ms | 48,8 ms |
| 44,1 kHz | 48 kHz / 1024 | 73,0 ms | 83,8 ms |
| 48 kHz (otra corrida) | 48 kHz / 512 | 70,5 ms | 79,7 ms |

Con la misma configuración varió entre 41 y 70 ms de una corrida a otra, mientras que la parte del transporte quedó fija en unos 25 ms. La diferencia aparece después de la entrega a OBS; probablemente es el buffer de audio que OBS elige al arrancar (sin confirmar). Estos datos no alcanzan para decir que una frecuencia sea mejor que otra.

## Límite conocido

Con la PC muy cargada, el envío a OBS puede tener algún corte breve. El receptor lo compensa subiendo la demora (de unos 25 a unos 33 ms en las pruebas). Si pasa seguido, subí BUFFER antes de conectar. La salida de FL Studio no se afecta. Por eso `Tools\test.ps1` puede marcar cortes en el grupo `transport` si se corre con otros programas exigiendo la CPU.
