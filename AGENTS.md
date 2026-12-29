# AGENTS.md

## Build

### MSVC (preferred — best filter/SmartScreen compatibility)

```bat
rc /nologo /i src /fo bzoom.res src\bzoom.rc
cl /std:c++20 /EHsc /W4 /O2 /DUNICODE /D_UNICODE src\main.cpp bzoom.res ^
   /Fe:bzoom.exe /link /SUBSYSTEM:WINDOWS user32.lib gdi32.lib shell32.lib
```

Or CMake: `cmake -B build -G "Visual Studio 17 2022" -A x64 && cmake --build build --config Release`

### Cross-compile (mingw-w64 — fallback)

```bash
x86_64-w64-mingw32-windres -I src src/bzoom.rc -O coff -o bzoom.res
x86_64-w64-mingw32-g++ -std=c++20 -O2 -municode -mwindows \
    src/main.cpp bzoom.res -o bzoom.exe -luser32 -lgdi32 -lshell32 -static
```

### Filter reputation notes

- MSVC > mingw for Microsoft filter/SmartScreen static heuristics
  (Rich header, standard MSVC section layout)
- Self-signing adds an Authenticode signature but no trust (cert not
  in trusted root CA); release builds are signed via SignPath (see
  CODE_SIGNING.md)

## Repo

- Releases: `dev-latest` rolling prerelease + tagged releases,
  produced by `.github/workflows/build.yml`
- Win32 + Magnification API, x64 only; canonical icon source in
  `assets/bzoom.svg`, embedded through `src/bzoom.rc`
