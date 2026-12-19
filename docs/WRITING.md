# Writing docs

Verified: 2026-12-19 · Covers: `scripts/ts/src/docs/check.ts`

Rules for everything under `docs/`. `just docs-check` (part of `just lint` and so `just ci`) enforces the mechanical ones: errors fail it, stale docs are warnings.

## What the docs are for

The docs are where an agent or person starts, not a second codebase. Each one should answer three questions: what is this part for, where does it live (files, recipes), and what would surprise someone reading the code for the first time. Leave everything else to the code.

## Rules

1. **One topic per file, at most 100 lines.** If it doesn't fit, split it by topic or cut it. A new file goes in the topic folder it belongs to, and in both lists in [README.md](README.md).
2. **Header:** the `# Title`, a blank line, then a metadata line, then one sentence saying what the file covers. The metadata line is ``Verified: YYYY-MM-DD · Covers: `path`, `path` ``: the date someone last checked the whole file against the code, and the files or folders it describes. Bump the date only after re-checking, not for any edit. `just docs-check` warns when a covered path has commits newer than the date; a commit that only moves files doesn't count. History goes in `git log`, not in the file.
3. **Point to the code, don't copy it.** Name the file, type or recipe (`DockLayoutItem`, `just glass nested`) and say what it does in a line. No struct layouts, shader code, call sequences, uniform lists or argument lists that the source already shows.
4. **Don't write what a command prints.** Recipe lists (`just --list`), feature lists (`Cargo.toml`), config keys (`main.xml`) and generated data go stale in the docs and stay right in the tool.
5. **Only what holds now.** No plans, roadmaps, TODO lists, audit backlogs, status reports, "next session" notes or diaries. Open work goes to GitHub issues. Keep a "ruled out, and why" note only when it saves someone from repeating a dead end; most live in [overview/decisions.md](overview/decisions.md).
6. **No numbers that drift** (timings, CPU, power, sizes, counts) unless the number is the point and is dated with its machine and build, as in [glass/performance.md](glass/performance.md). Fixed values from config or code are fine.
7. **Change the doc with the code.** A commit that changes documented behaviour updates or deletes the doc in the same commit. A doc you can't keep accurate is better deleted.
8. **Plain, short sentences.** One line per paragraph or list item (no hard wrapping), so line counts stay honest. Tables for lookups, bullets for lists, prose for reasons. No bold-for-emphasis on every line, no emoji, no marketing tone.
9. **Relative links only**, and they must resolve (`just docs-check` checks).
10. **Say how sure a claim about someone else's software is.** Facts about Apple's Liquid Glass, Plasma or a vendor's protocol say where they come from (a dump, a doc, an observation) when that changes how far to trust them. Vendor protocol details belong in the driver's source comments, not here.
11. **User-facing READMEs stay out of `docs/`.** The root and component `README.md` files are for people installing and using Fluctus; see [dev/readme.md](dev/readme.md).

## Before adding a section, ask

- Would an agent find this faster by reading the code or running a command? Then skip it.
- Is it true for every build, or only today's? If only today's, stamp it or drop it.
- Will someone remember to update it? If not, make it shorter until they will.
