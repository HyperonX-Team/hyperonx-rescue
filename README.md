# HyperonX Rescue

[![CI](https://github.com/HyperonX-Team/hyperonx-rescue/actions/workflows/ci.yml/badge.svg)](https://github.com/HyperonX-Team/hyperonx-rescue/actions/workflows/ci.yml)
[![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)

> **Make abandoned software maintainable again.**
>
> Point it at an inherited C/C++ codebase. Get back an interactive architecture map,
> characterization tests that pin current behavior, and a small, reviewable migration plan.

Nobody understands the system. Rescue turns that into something you can reason about
and safely change.

---

## The problem

You inherit a 10-year-old codebase. The author is gone. There are no tests, no docs,
and a Makefile that only builds on one developer's laptop. Every "modernization" tool
promises automated rewrites — and silently changes behavior nobody documented.

Rescue does the opposite. It **maps** what exists, **pins** what it does, and
**proposes** small steps a human reviews. It never claims an automated change is safe.

## The wow moment

```
$ rescue report ./legacy-service
Rescue report generated in ./legacy-service

  rescue-map.html   (open in a browser)
  rescue-scan.json
  rescue-PLAN.md
  tests/characterization_baseline.cpp

System health: 81/100
```

Open `rescue-map.html`: a self-contained, interactive force-directed graph of your
architecture. Risk-coloured nodes, hotspots ranked "fix first", click any file for
fan-in/fan-out, complexity, and coupling. No server, no CDN, no dependencies — one file.

## What it actually does

| Command | Output |
|---|---|
| `rescue scan <repo>` | File/function/LOC inventory, coupling metrics, health score, hotspots |
| `rescue map <repo>` | Self-contained interactive HTML architecture graph |
| `rescue characterize <repo>` | Compilable C++ baseline suite that fails on structural drift |
| `rescue plan <repo>` | Risk-rated, ordered migration steps as Markdown or JSON |
| `rescue report <repo>` | All of the above in one pass |

### First product scope (deliberate)

**One ecosystem:** C/C++ source trees.  
**One migration type, done properly:** Makefile → CMake, plus `untested → tested`
and `monolith → modules` plans layered on the same analysis.

## Install

### Prebuilt binary

Download the archive for your platform from [Releases](../../releases), or build from source.

### Build from source

Requires a C++17 compiler and CMake ≥ 3.16.

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
```

The binary is `build/rescue` (`build\rescue.exe` on Windows).

## Usage

```bash
# Full report
rescue report ./legacy-service --out-dir ./rescue-out

# Just the map
rescue map ./legacy-service --out architecture.html

# Just the plan, as JSON for tooling
rescue plan ./legacy-service --type make-to-cmake --format json

# Baseline before you touch anything
rescue characterize ./legacy-service --out tests/characterization_baseline.cpp
g++ -std=c++17 tests/characterization_baseline.cpp -o baseline && ./baseline
```

### What "characterization tests" means here

Rescue pins **structural facts** it can verify — file inventory, LOC budget,
function counts, coupling. It deliberately does **not** fabricate behavioral
assertions it cannot check. Behavioral tests for real logic are listed for a human
to write, against the exact functions the map identifies. That honesty is the point:
a false sense of safety is worse than none.

## How it works

```
scanner  →  graph  →  ┬─ html_map        (interactive report)
                      ├─ characterization (behavior baseline)
                      └─ migration        (reviewable plan)
```

- **Scanner** walks the tree, parses includes, estimates per-function cyclomatic
  complexity from branch/boolean-operator density, and records TODO/FIXME/HACK markers
  as debt signals.
- **Graph** builds the include dependency graph, computes fan-in/fan-out, instability,
  a composite risk score, topological build order, cycle detection, and a health score.
- **Outputs** are pure functions of the analysis — deterministic and diffable.

### Risk model

```
risk = 0.55·complexity + 0.20·coupling + 0.15·volume + 0.10·debt_markers
```

Files ≥ 55 are hotspots. Complexity dominates because cyclomatic complexity > 10 is the
single strongest predictor of where bugs and fear live.

## Design principles

1. **Never auto-apply a change.** Every migration step is a human-reviewed PR.
2. **Record observed behavior, not intended behavior.** If unsure, write a test first.
3. **Dual-build until proven.** Keep the old build path for one full release.
4. **Small, reviewable steps.** Each plan step is independently verifiable.
5. **Zero runtime dependencies.** One static binary; the HTML report is one file.

## Repository layout

```
src/            core library + CLI
tests/          dependency-free test suite (exit code 0/1) + CTest smoke tests
examples/       legacy-demo: an intentionally messy inherited C project
docs/           architecture notes and example output
.github/        CI (build+test matrix) and release (multi-OS binaries)
```

## CI: it runs on real GitHub runners

Every push builds and tests on **ubuntu-latest, macos-latest, windows-latest**
(GCC, Clang, AppleClang, MSVC), runs the full core suite, then executes `rescue report`
against the bundled legacy demo and uploads the generated map, plan, JSON, and baseline
as workflow artifacts. Releases are built and attested on all three OSes.

## Who it's for

Agencies and companies maintaining products whose original authors are gone. The
deliverable is confidence: a map you can show a client, a baseline CI enforces, and a
plan you can hand to a reviewer.

## License

MIT — see [LICENSE](LICENSE).
