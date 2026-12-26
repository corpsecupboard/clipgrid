BUILD (Windows)
1. Install Visual Studio 2022 (Desktop development with C++), CMake and Git.
2. In this folder:
   cmake -B build
   cmake --build build --config Release
3. Copy build\ClipGrid_artefacts\Release\VST3\ClipGrid.vst3 to C:\Program Files\Common Files\VST3
4. In Studio Pro, rescan plug-ins and add ClipGrid as an instrument.

USE
- Click + or drag a loop onto a cell. Right-click clears it.
- Set the project tempo to match the loop BEFORE loading it.
- Click a clip or Scene to launch on the next bar (orange = queued, green = playing).
- MIDI: notes 36-51 clips (row by row), 52-55 scenes, 56 stop all.
