# Versions, channels and releases

Verified: 2026-12-19 · Covers: `scripts/ts/src/release`, `scripts/ts/src/install/channel.ts`, `CHANGELOG.md`, `packaging/arch`, `compat`, `scripts/ts/src/compat`, `.github/workflows/compat.yml`

How Fluctus is versioned, how `just update` picks what to build, how to cut a release, and which Plasma releases it was tested on.

## One version

- The whole repository shares one version, `project(fluctus VERSION …)` in the root `CMakeLists.txt`. Releases are tags `vX.Y.Z` on `main`.
- `scripts/ts/src/release/bump.ts` lists every other place it is written: `Cargo.toml` and `Cargo.lock` (liquidglass, particles), `flake.nix`, both PKGBUILDs, and `KPlugin.Version` in each `metadata.json`, which is what Plasma's About page shows. scintilla keeps its own version as a standalone crate.
- Between releases the files keep the last released version. `just version` (and `just doctor`) print the checkout's own: `0.3.0` on the tag, `0.3.0+4.gabc1234` four commits later, `.dirty` with local changes.

## Channels

- `just update` follows `stable` by default: the newest `vX.Y.Z` tag, or `main` before the first release. `just update channel=main` follows `main`. The choice is saved in `$XDG_STATE_HOME/com.kogical.fluctus/channel`.
- It fetches `origin` and moves only a checkout it could have put there itself: on `main`, or detached at a release tag, with no changes to tracked files. Anything else (a feature branch, a worktree, local edits) is rebuilt as it is, with a notice.
- After moving, it re-runs itself so the new version's scripts do the install.
- `just wizard` moves the checkout the same way, then skips any extension that version doesn't ship (one only on `main`, when following `stable`) and leaves its installed copy alone. It uninstalls before moving, since an older release can't remove an extension it doesn't know.
- `just <component> update` never moves the checkout: one component on a different version than the rest is not a state anyone tests.
- So `main` can take half-finished work behind the stable channel; anyone who wants it opts in.

## Cutting a release

1. `just release prepare X.Y.Z` on a clean branch: writes the version everywhere and drafts the `CHANGELOG.md` section from Conventional Commit subjects since the last tag (`feat` → Added, `fix` → Fixed, `perf` → Faster, `!` or `BREAKING CHANGE:` → Breaking changes; everything else is left out).
2. Edit the draft into notes a user would read, commit as `chore(release): X.Y.Z` and merge it through a pull request.
3. On the merged, up-to-date `main`: `just release publish` tags `vX.Y.Z`, pushes the tag and creates the GitHub release from that changelog section (needs `gh`).

## Packages

- `packaging/arch/fluctus` builds the release tag named by its `pkgver`; `packaging/arch/fluctus-git` builds `main`, with `pkgver()` derived from `git describe`.
- Before the first tag, `fluctus-git` reports `0.2.0.r<commits>.g<sha>`, the scheme it used before releases existed, so pacman never sees a downgrade.

## Plasma compatibility

- `compat/plasma.json` lists each Plasma release someone ran Fluctus on, newest first: `status` (`works` or `broken`), the Fluctus version tested, the date and notes. `just lint` validates it and fails on `untested`.
- Every 6 hours `.github/workflows/compat.yml` runs `just compat propose`: when the newest stable Plasma (from plasma-workspace's tags; patch .80 and up are betas) isn't listed, it opens one pull request from `bot/plasma-compat` adding it as `untested`. A person tests it, fills in the entry and merges.
- A newer release replaces that pull request instead of opening a second, so releases nobody got to are never recorded. It leaves a release alone once its pull request was closed without merging, or while its open pull request already proposes it.
- Pull requests opened with the workflow's token don't start CI; pushing the filled-in entry does. The repository must allow GitHub Actions to create pull requests (Settings → Actions → General).
