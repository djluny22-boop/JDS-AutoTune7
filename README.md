# JDS AutoTune (VST3, Windows)
Corrector de afinación en tiempo real para voz.

## Compilar en GitHub
1. En github.com: **New repository** → nombre `JDS-AutoTune` → Create.
2. Pulsa **uploading an existing file**, arrastra TODO el contenido de esta carpeta (incluida `.github`) y pulsa **Commit changes**.
3. Pestaña **Actions**: espera la marca verde. Entra y descarga **JDS-AutoTune-VST3-Windows** en *Artifacts*.

## Instalar en FL Studio
1. Descomprime y copia la carpeta `JDS AutoTune.vst3` en `C:\Program Files\Common Files\VST3\`.
2. FL Studio → Options → Manage plugins → Find installed plugins.
3. Ponlo en el canal de la voz en el Mixer.

**Modo MIDI:** en el wrapper del plugin elige un *MIDI Input port* y usa ese mismo número en un canal *MIDI Out*.
