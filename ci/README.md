# CI/CD

bzoom is a plain Win32 C++ application: one main translation unit, a resource
script, and no external runtime dependencies. GitHub Actions builds and checks
the public repository.

## Build pipeline

`.github/workflows/build.yml`:

1. checks out full history (`fetch-depth: 0`) so the build number is stable;
2. runs `ci/Write-BuildInfo.ps1` to regenerate `src/build_info.h`;
3. compiles `src/main.cpp` and `src/bzoom.rc` with MSVC;
4. optionally signs the binary through SignPath when the repository variables
   and secrets are configured;
5. packages `bzoom.exe`, `README.md`, `LICENSE`, and the exact `build.txt`
   identity into `bzoom-<version>-win64-portable.zip` plus a SHA-256 file;
6. refreshes the rolling `dev-latest` prerelease on pushes to `main` and
   creates normal releases for version tags.

Development build identities use:

```text
<base-version>-dev.<commit-count>.g<short-sha>
```

For example: `0.1.0-dev.6.g862c8a1`. Version tags such as `v0.1.0` use the
plain release version. The same identity is embedded in the executable's
Windows `VERSIONINFO` resource and shown in the splash screen and Version
dialog.

No SDK import library is needed for the Magnification API: `Magnification.dll`
is loaded at runtime with `LoadLibrary`/`GetProcAddress`.

## Security checks

`.github/workflows/security.yml` runs gitleaks, zizmor, and a semgrep
generic-mode ruleset ([sast/win32-security.yml](sast/win32-security.yml))
targeting this codebase's sensitive surface: global hooks, input synthesis,
dynamic DLL binding, unsafe string APIs, shell execution, and registry writes.

## Local reproduction

From a Visual Studio developer prompt:

```bat
pwsh ci/Write-BuildInfo.ps1
rc /nologo /i src /fo bzoom.res src\bzoom.rc
cl /std:c++20 /EHsc /W4 /O2 /DUNICODE /D_UNICODE src\main.cpp bzoom.res ^
   /Fe:bzoom.exe /link /SUBSYSTEM:WINDOWS user32.lib gdi32.lib shell32.lib ole32.lib propsys.lib shlwapi.lib uuid.lib
```
