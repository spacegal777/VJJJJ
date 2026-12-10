# Distribution

VJJJJ is distributed as software only — a zip of the application, without its source (ADR-029).

## Building the release

```
powershell -File scripts/package.ps1            # Release build + all tests, then package
powershell -File scripts/package.ps1 -NoBuild   # package the existing Release build
```

The output goes to `build/dist/`:

| File | Contents |
|---|---|
| `VJJJJ-<version>-win64.zip` | `VJJJJ.exe`, `shaders/`, `examples/showcase.vjjjj`, the FFmpeg and DXC DLLs, the app-local Visual C++ runtime, `README.txt`, `LICENSE.txt`, `THIRD_PARTY_NOTICES.txt` and `licenses/` |
| `VJJJJ-<version>-ffmpeg-source.zip` | The FFmpeg n7.1.1 tree exactly as compiled (vcpkg patches applied), plus `BUILD.txt` with the configure command |

The version comes from `vcpkg.json`.

## macOS (ADR-053)

```
scripts/package.sh             # Release build + tests, then package (VJJJJ_DXC_DIR must be set)
scripts/package.sh --no-build  # package the existing Release build
```

The macOS CI workflow runs it on every push and keeps the results as artifacts for 30 days
(Actions → the `macos` run → Artifacts):

| File | Contents |
|---|---|
| `VJJJJ-<version>-macos-arm64.zip` | `VJJJJ.app` (Apple Silicon, macOS 14 or later; shaders, `examples/showcase.vjjjj`, the FFmpeg and DXC dylibs, `licenses/` inside the bundle), `README.txt`, `LICENSE.txt`, `THIRD_PARTY_NOTICES.txt` |
| `VJJJJ-<version>-ffmpeg-source-macos.zip` | The FFmpeg tree exactly as compiled for macOS, plus `BUILD.txt` |

- The app is ad-hoc signed, not notarized. The first time, macOS refuses to open it: open
  System Settings → Privacy & Security and click "Open Anyway" next to the VJJJJ message (on
  macOS 14, right-click the app → Open also works). Later starts need nothing.
- The same rules apply as on Windows: publish both zips together, FFmpeg stays LGPL and in
  separate dylibs (`Contents/Frameworks`).
- **Check the package before publishing:** unzip it outside the repository and run

  ```
  VJJJJ.app/Contents/MacOS/VJJJJ VJJJJ.app/Contents/Resources/examples/showcase.vjjjj --play --run-seconds 12
  ```

  It must exit with code 0.

## Rules

- **Publish both zips together**, on the same page. The source zip is how the LGPL 2.1
  obligation for the FFmpeg DLLs is met. `THIRD_PARTY_NOTICES.txt` also promises the source on
  request for three years.
- **The FFmpeg build must stay LGPL.** The script refuses to package a build configured with
  `--enable-gpl`, `--enable-nonfree` or `--enable-version3`.
- **FFmpeg stays in separate DLLs**, so users can replace them. Do not link it statically.
- **`dxil.dll` and the Visual C++ runtime are Microsoft distributable code.** Their terms require
  end users to agree to terms that protect Microsoft. This is clause 4 and the disclaimer in
  `packaging/LICENSE.txt`.
- **Release builds run without the D3D12 debug layer** by default, so end users do not need the
  Windows "Graphics Tools" feature.
- **Check the package before publishing:** extract the zip outside the repository and run:

  ```
  VJJJJ.exe examples\showcase.vjjjj --play --run-seconds 12 --shaders <dir>\shaders
  ```

  It must exit with code 0.
  - Pass `--shaders`, because this repository's own builds prefer the source tree's shaders.

## Not covered yet

- macOS: no notarization (Gatekeeper asks once), no DMG.
- No code signing: Windows SmartScreen warns on first start.
- No installer and no auto-update.
- No Start-menu entry.
- Never tested on a PC without Visual Studio installed.
