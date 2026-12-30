#pragma once

// Fallback identity for ad-hoc local builds. CI regenerates this file with
// ci/Write-BuildInfo.ps1 before compiling so distributed binaries carry the
// exact source/build identity.
#define BZOOM_BASE_VERSION "0.1.0"
#define BZOOM_BUILD_ID "0.1.0-dev.local"
#define BZOOM_FILEVERSION_MAJOR 0
#define BZOOM_FILEVERSION_MINOR 1
#define BZOOM_FILEVERSION_PATCH 0
#define BZOOM_FILEVERSION_BUILD 0
