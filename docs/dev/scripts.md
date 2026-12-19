# Scripts

Verified: 2026-12-19 · Covers: `scripts/ts`, `scripts/just`

The TypeScript behind every `just` recipe: where it lives, how it is checked, and the conventions a new script follows.

## Layout

- `scripts/just/*.just` are the recipes. Each one only runs a script (`{{ bun }} {{ ts }}/…`), so the recipe list stays readable and the logic stays testable.
- `scripts/ts/` is one Bun package: `package.json` pins Bun in `packageManager`, `bunfig.toml` configures `bun fmt`, `bun lint` and `bun test`, and `tsconfig.json` is what `bun check` reads.
- `scripts/ts/src/<area>/` groups scripts by what they act on (`build`, `install`, `doctor`, `glass`, `demo`, …). `src/lib/` holds what several share: argument parsing and `main()` (`cli.ts`), paths and settings (`paths.ts`), the component table (`components.ts`), CMake and plasmashell helpers.
- Fixtures a script loads (KWin scripts, QML harnesses, recorded bench results) sit next to it.

## Why Bun

One tool runs, type-checks, formats, lints and tests the scripts, and its built-ins (`Bun.$`, `Bun.Glob`, `Bun.Image`, `Bun.semver`) replace the shell, Python and image libraries the scripts would otherwise need. `main()` stops with a clear message on a Bun older than `MIN_BUN` in `src/lib/cli.ts`.

## Checks

- `just scripts check` installs the type definitions, then runs `bun fmt --check`, `bun lint --type-aware`, `bun check` and `bun test`. `just ci` includes it.
- `just scripts fmt` formats. Tests are `*.test.ts` next to the code they test.

## Writing a script

- Start with the SPDX lines, then a comment block that says what the script does and its usage: `--help` prints that block.
- Wrap the body in `main(import.meta.path, async () => …)`. Stop with `die(message, code)`; a failed `$` command exits with its own code.
- Use Bun's APIs first and `node:` modules only where Bun has none (directories, `parseArgs`). `import`, never `require`; the lint config enforces it and type-only imports.
- Parse arguments with `args()` from `src/lib/cli.ts`: it also accepts just's `name=value` style.
- Recipes that pass arguments use `[positional-arguments]` and `"$@"`, so quoting survives. Recipes that take paths from the user also use `[no-cd]`, so the paths resolve from where `just` was run.
- New scripts are Apache-2.0, even when they drive the GPL effect.
