# CI/CD

bzoom is a plain Win32 C++ application (single translation unit, no external
dependencies). The build job requires a self-hosted Windows runner with these
labels:

- `self-hosted`
- `windows`

## Runner prerequisites

1. Provide the MSYS2 **UCRT64** toolchain on the persistent build drive:

   ```powershell
   Test-Path G:\msys64\ucrt64\bin\g++.exe   # expected: True
   ```

2. The workflow prepends `G:\msys64\ucrt64\bin` and `G:\msys64\usr\bin` to
   `PATH` before invoking `g++`. This is **required**: `cc1plus.exe` fails
   silently (exit 1, no output) when it cannot find its support DLLs.
3. Register a Forgejo Actions runner (`forgejo-runner`/`act_runner`) for the
   repository or instance with the `windows` label.

No SDK import libraries are needed: `Magnification.dll` is loaded at runtime
via `LoadLibrary`/`GetProcAddress`, and `user32`/`gdi32`/`shell32` come from
the mingw-w64 import libs. The `-static` flag keeps libgcc/libstdc++ out of
the runtime dependency list, so the produced `bzoom.exe` is fully portable.

## Pipeline behavior

- Branch pushes and same-repo pull requests compile `src\main.cpp` into
  `bzoom.exe`, then upload `bzoom-<version>-win64-portable.zip` plus its
  SHA-256 checksum as a workflow artifact (30-day retention).
- Pull requests from forks are skipped — untrusted code must not run on the
  persistent runner.
- Every master push also refreshes the rolling `dev-latest` prerelease so the
  package is always downloadable; tag pushes create versioned releases.
- The `release` job runs on the same Windows runner (no `ubuntu-latest`
  runner exists on this Forgejo instance) and publishes release assets via
  the REST API (idempotent: same-name assets are replaced).

## Security checks

`security.yml` is intentionally non-blocking (`continue-on-error`) until
rulesets are tuned. It runs gitleaks, zizmor, trivy and a semgrep
generic-mode ruleset ([sast/win32-security.yml](sast/win32-security.yml))
targeting this codebase's surface — global hooks, input synthesis,
dynamic DLL binding, unsafe string APIs, shell exec and registry writes.
A self-hosted job adds cppcheck and `gcc -fanalyzer`, which need the real
Win32 headers from the UCRT64 toolchain. Each job uploads a SARIF
artifact and pushes a findings count to VictoriaMetrics.

## Local reproduction

The exact command the CI uses, run from the repository root on the runner:

```powershell
$env:Path = "G:\msys64\ucrt64\bin;G:\msys64\usr\bin;$env:Path"
G:\msys64\ucrt64\bin\g++.exe -std=c++20 -O2 -municode -mwindows `
  src\main.cpp -o bzoom.exe -luser32 -lgdi32 -lshell32 -static
```
