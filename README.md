# HyperonX Rescue

[![CI](https://github.com/HyperonX-Team/hyperonx-rescue/actions/workflows/ci.yml/badge.svg)](https://github.com/HyperonX-Team/hyperonx-rescue/actions/workflows/ci.yml)
[![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)
[![Discord](https://img.shields.io/badge/discord-join-5865F2?logo=discord&logoColor=white)](https://discord.gg/qtS7NvaZc2)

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
  rescue.sarif      (GitHub code scanning)
  rescue-PLAN.md
  tests/characterization_baseline.cpp

System health: 81/100, 7 findings
```

Open `rescue-map.html`: a self-contained, interactive **dashboard** of your architecture.
A force-directed dependency graph, a complexity-distribution histogram, a live search box,
and switchable tables for hotspots, findings, complexity, and topological build order.
Risk-coloured nodes, click any file for fan-in/fan-out, complexity, nesting, comment ratio,
guards and per-file findings. No server, no CDN, no dependencies — one file.

## What it actually does

| Command | Output |
|---|---|
| `rescue scan <repo>` | File/function/LOC inventory, coupling, complexity, health score, findings |
| `rescue map <repo>` | Self-contained interactive HTML dashboard (graph + 5 views) |
| `rescue characterize <repo>` | Compilable C++ baseline suite that fails on structural drift |
| `rescue plan <repo>` | Risk-rated, ordered migration steps as Markdown or JSON |
| `rescue diff <before> <after>` | Structural diff with a SAFE / REGRESSION verdict and exit code |
| `rescue sarif <repo>` | SARIF 2.1.0 for GitHub code scanning / any SARIF consumer |
| `rescue report <repo>` | All of the above in one pass |

### Why the parse is real, not regex

Earlier analyzers guess from raw text and count `if` inside strings and comments. Rescue
ships a **hand-written C/C++ lexer** (`src/lexer.cpp`) that tokenizes strings (including raw
strings), char literals, comments, and preprocessor lines with continuations. Every metric —
function detection, cyclomatic complexity, include edges, TODO tracking — is computed from
tokens, so the numbers hold up on real code.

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

# Prove a migration step didn't regress the system (exit 1 on regression)
rescue diff ./legacy-service-before ./legacy-service-after --out DIFF.md

# Feed findings into GitHub code scanning
rescue sarif ./legacy-service --out rescue.sarif
```

### Migrating safely: the diff gate

`rescue diff` compares two snapshots and returns a machine-checkable verdict. It exits
`1` when health drops, new cycles appear, new hotspots appear, or too many files got
riskier — so you can gate a PR on "this refactor actually helped":

```bash
rescue diff before/ after/ || echo "blocking: structural regression"
```

### What "characterization tests" means here

Rescue pins **structural facts** it can verify — file inventory, LOC budget,
function counts, header guards, and per-function complexity ceilings. It deliberately does
**not** fabricate behavioral assertions it cannot check. Behavioral tests for real logic
are listed for a human to write, against the exact functions the map identifies. That
honesty is the point: a false sense of safety is worse than none.

## How it works

```
            ┌─ lexer (tokens: strings, comments, preprocessor)
input C/C++ ┤
            └─ scanner → graph ──┬─ html_map        (interactive dashboard)
                                 ├─ characterization (behavior baseline)
                                 ├─ migration        (reviewable plan)
                                 ├─ diff             (regression gate)
                                 └─ sarif            (code scanning)
```

- **Lexer** tokenizes real C/C++ so keywords in strings/comments never skew metrics.
- **Scanner** walks the tree, extracts functions (definition vs declaration, params,
  nesting), includes, TODO/FIXME/HACK markers, and header guards — all from tokens.
- **Graph** builds the include dependency graph, computes fan-in/fan-out, instability,
  a composite risk score, topological build order, cycle detection, findings, and health.
- **Outputs** are pure functions of the analysis — deterministic and diffable.

### Risk model

```
risk = 0.50·complexity + 0.18·coupling + 0.14·volume + 0.10·nesting + 0.08·debt
```

Files ≥ 45 are hotspots. Complexity dominates because cyclomatic complexity > 10 is the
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

## Community

Questions, bugs, or war stories from an inherited codebase? Join the Discord:

**[discord.gg/qtS7NvaZc2](https://discord.gg/qtS7NvaZc2)**

## License

MIT — see [LICENSE](LICENSE).
