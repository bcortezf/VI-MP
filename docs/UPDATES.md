# Updates and release channels

`vimp.exe` updates itself from this repo's GitHub releases (`cli/src/update.rs`). There are two channels:

| Channel | Built from | GitHub release | Tag | Who gets it |
|---|---|---|---|---|
| Stable (default) | `main` | a normal release ("Set as the latest release") | `v0.2.3` | everyone |
| Beta | `develop` | a **pre-release** ("Set as a pre-release") | `v0.2.3-beta.1`, `-beta.2`... | testers who pick Beta |

- Stable asks for `/releases/latest`, which GitHub never points at a pre-release or a draft.
- Beta asks for the last 30 releases (`/releases`) and takes the newest version of all, pre-releases
  included. When the stable `v0.2.3` comes out it is newer than every `v0.2.3-beta.N`, so testers land
  on it too.
- Versions compare as semver: `0.2.3-beta.1 < 0.2.3-beta.2 < 0.2.3-rc.1 < 0.2.3 < 0.2.4-beta.1`.
- Nothing goes backwards: a tester on `0.2.3-beta.2` who goes back to Stable stays there until a stable
  version newer than that comes out (`0.2.3`).

Testers pick the channel in Settings > Updates > Channel, or with `vimp config update_channel beta`
(`stable` to go back). `vimp update --beta` / `--stable` uses a channel for one run.

## Branches

```
feature branches ──> develop ──(beta pre-release v0.2.3-beta.N)──> testers
                        │
                        └──(merge when it is good)──> main ──(release v0.2.3)──> everyone
```

1. Features go into `develop`.
2. To hand testers a build: set `version` in `cli/Cargo.toml` to `0.2.3-beta.1` (the next stable number
   with `-beta.N`; it is what the updater compares), build the release zip from `develop`, tag
   `v0.2.3-beta.1` and publish it on GitHub as a **pre-release** with the zip attached.
3. Fixes for testers: `-beta.2`, `-beta.3`... the same way.
4. When it is good: merge `develop` into `main`, set `version` to `0.2.3`, build, tag `v0.2.3` and publish a
   normal release. Stable and Beta both get it.

## What a release needs

- One asset named `*-windows-x64.zip`, with `vimp.exe` at its root or inside one folder (as
  `VI-MP-v0.2.3-windows-x64/`). GitHub's SHA-256 of the asset is checked before installing.
- Updates replace the files beside `vimp.exe`. Never replaced: `config.ini`, `vimp.ini`, and any file
  already in the `server` folder (`server.cfg`, resources).
- A `vimp.exe` built in the repo (`target\release`) does not update itself.

## Testing an update without GitHub

`VIMP_UPDATE_URL` replaces the API address and `VIMP_FAKE_VERSION` the version vimp.exe believes it is:

```
set VIMP_UPDATE_URL=file:///C:/test/fake-api.json
set VIMP_FAKE_VERSION=0.2.0
vimp update
```

`fake-api.json` is one release object, or a list of them for Beta, with `tag_name`, `prerelease`, and an
asset with `name`, `size`, `digest` (`sha256:...`) and a `browser_download_url` (`file:///...` works).
