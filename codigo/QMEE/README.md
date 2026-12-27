# QUE MIERDA ESTOY ESCUCHANDO? 0.1.0
VST3 de Windows x64 que dice la tonalidad, el BPM y el acorde de lo que suena. El audio pasa sin cambios y sin latencia.

**Uso en FL Studio:** ponelo en un slot del mixer del canal que querés analizar y dale play. En unos segundos aparecen KEY y TEMPO. Para un tema guardado, soltá el archivo en la ventana o tocá FILE (WAV, AIFF, FLAC, OGG, MP3; hasta 30 minutos).

- Botones chicos debajo de KEY y TEMPO: otras lecturas posibles, clic para elegirlas. TAP: BPM a mano.
- COPY copia el resultado. HOLD lo congela. Perillas de la tele: History (arriba) y Sensitivity (abajo).
- `= A# minor`: el mismo tono con el nombre que usa autoTROLL.

**Compilar y probar:** `Tools\build.ps1 <carpeta para capturas>` (CMake, Visual Studio Build Tools 2022 y JUCE 9.0.7 en `%USERPROFILE%\tools\JUCE`).

## Cómo funciona
- `Source/PluginProcessor`: el hilo de audio solo copia a una cola sin bloqueos; un hilo aparte analiza y otro lee archivos.
- `Source/DSP/Analyzer`: notas por picos de FFT de 370 ms contra los perfiles de Albrecht y Shanahan (2013); golpes por aumento de energía en 36 bandas y tempo por autocorrelación.
- KEY SCORE: parecido (0 a 1) con el perfil. Alto: 0,80 o más y 0,08 de ventaja sobre la segunda. Medio: 0,68 y 0,035. TEMPO SCORE: regularidad del pulso. Alto 0,55, medio 0,35. No son porcentajes de certeza.
- Sin evidencia suficiente dice UNKNOWN.

## Límites
- Una tonalidad y su relativa usan las mismas notas: en loops cortos puede elegir la otra. Mirá las alternativas.
- La mitad o el doble del BPM suelen ser igual de válidos (71/142, 87/174).
- Solo mayor y menor. Acordes solo mayores y menores. Compás solo 3/4 y 4/4.
- El arte de los personajes sale de imágenes del usuario: hace falta autorización antes de distribuir.
