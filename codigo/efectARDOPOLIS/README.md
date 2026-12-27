# efectARDOPOLIS 0.3.0
VST3 de Windows x64: efectos por regiones, dibujados sobre el audio del canal.

**Efectos:** Gate, Reverse, Stutter, Tape Stop, Filter, Bitcrusher, Distortion, Delay, Reverb, Pitch Shift, Formant Shift, Chorus, Phone, Vibrato, Freeze, Glitch, Flanger y Stereo Pan. Trae presets como Demon, Ardilla, Teléfono, Stutter trap o Eco dub.

**Uso en FL Studio:** ponelo en un slot del mixer.

**Compilar y probar:** `Tools\build.ps1 <carpeta para capturas>` (CMake, Visual Studio Build Tools 2022 y JUCE 9.0.7 en `%USERPROFILE%\tools\JUCE`).

## Código
- `Source/FxEngine`: el procesamiento de audio. `Source/Regions.h`: efectos, parámetros y presets.
- `Source/PluginProcessor` y `Source/PluginEditor`: el plugin y su interfaz.
