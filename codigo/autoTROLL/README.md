# autoTROLL 0.1.0
VST3 de Windows x64: afina la voz en tiempo real y le agrega vibrato. Para una sola voz (no acordes).

**Uso en FL Studio:** ponelo en un slot del mixer donde entra la voz, elegí Key y Scale, y cantá. Speed 0 ms suena robot; 70 ms o más, natural. La perilla Vibrato agrega vibrato; en 0 solo afina. Clic en una nota la permite o la prohíbe (pasa a Custom).

**Compilar y probar:** `Tools\build.ps1 <carpeta para capturas>` (CMake, Visual Studio Build Tools 2022 y JUCE 9.0.7 en `%USERPROFILE%\tools\JUCE`).

## Cómo funciona
- `Source/DSP/PitchEngine`: detector de tono (autocorrelación normalizada cada 3 ms) y desplazador TD-PSOLA causal. Conserva duración y formantes. Consonantes, ruido y silencio pasan idénticos, solo retrasados.
- `Source/State`: parámetros con IDs estables, escalas y presets. `Source/UI`: interfaz y mascota.
- Low Latency informa 5 ms; High Quality, 20 ms.

## Límites
- Al empezar cada nota hacen falta unos dos ciclos de voz (10 a 25 ms) para reconocer el tono: ese arranque sale sin corregir.
- En Low Latency, con notas por debajo de unos 100 Hz, el retraso real puede variar algunos ms alrededor de los 5 informados.
- El detector usa la suma de L y R: una voz con los canales en contrafase no se detecta.
- El arte de la mascota sale de imágenes de referencia: hace falta autorización antes de distribuir el plugin.
