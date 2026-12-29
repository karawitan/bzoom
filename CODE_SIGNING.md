# Code signing policy

## Official repository

`github.com/karawitan/bzoom` is the only official source for bzoom
releases.

## What is signed

- `bzoom.exe` inside every published `bzoom-*-win64-portable.zip`
  release asset

## How signing happens

- Signing is performed **only** by the CI release workflow
  (`.github/workflows/build.yml`) via
  [SignPath.io](https://signpath.io) — never by hand, never from a
  developer machine. The signed artifact is produced directly from the
  source in this repository by the workflow.
- The signing certificate is issued to **SignPath Foundation**, which
  vouches that the binary was built from this open-source repository.
- Releases and their assets are created by the repository owner only.

## Verification

Check the Authenticode signature on `bzoom.exe`:

```powershell
Get-AuthenticodeSignature .\bzoom.exe
```

Expected signer certificate subject contains `SignPath Foundation`,
issuer chains to a public CA root.

## Privacy

See [PRIVACY.md](PRIVACY.md).
