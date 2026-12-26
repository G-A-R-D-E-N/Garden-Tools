# Review rules for GardenTools

These come from what the team fixed before merge in recent pull requests. Report a problem in these areas whenever the code shows it. They never replace judging the code itself.

## Tests
- A test must be able to fail. Report assertions that accept skip, fail or unverified as a pass, `GTEST_SKIP` that hides a real regression, expectations that are always true, and tests that pass against the old code too.
- New branches, refusals and error paths need a test. Say which realistic regression the missing test would catch. Do not ask for getter, setter or mock-only tests.
- Real-data tests run only on the Fallout 4 data runner (`*_real.cpp`). Do not ask for them in the unit suites.

## Failure, cancel and skip paths
- A run that was cancelled, partly skipped, or could not read its input must not report pass, complete or absent. Report any status that hides the first failure, tallies an error as "absent", or reads an empty file as "nothing found".
- Report cleanup that is missed on failure, cancel or shutdown (scratch folders, worker threads that never start, runs left marked active, stamps or markers written before the work succeeds).
- Report a silent fallback that logs nothing.

## Safety
- Path guards must survive `\\?\` and `//?/` prefixes and `..`. Report any read or write outside the MCP path policy or the data-folder guard.
- Text from a pull request or a plugin that is posted to GitHub or put into a command must be escaped or scrubbed. Report raw Markdown, unscrubbed user or machine names, and values echoed into workflow commands.

## paths: PluginEditTool/web/**
- Async UI: report results dropped or overwritten when the user edits, switches tabs or panels, or starts another run while a save or run is in flight. Report a failed status probe that disables the panel until reload.

## paths: Radicle/**
- A new C API wrapper must follow the `FLAT_WRAPPERS_FREEZE` policy, and the ABI number in the code notes must match the header.
- Round-trip checks must compare fields, not only length. Save paths must check the expected source hash for every stage.
- Plugin edits that add masters must keep load order. Report checks that over-refuse real plugins.
- Python tools in `Radicle/tools` that parse with regexes must not skip unmatched rows silently.

## paths: docs/**, **/docs/code-notes/**
- Notes must match the code and each other: cited files, symbols, ABI numbers and counts must exist and agree. Report notes that claim changes the diff does not make, sections that contradict each other, and links to files that do not exist.
- Explanations belong in the private G-A-R-D-E-N/CodeNotes repo, not in source comments and not in this repo. Report any file a pull request adds under a `code-notes` folder here. A source comment must not cite a deleted or renamed note.

## Scope
- Report unrelated edits in a pull request, such as duplicated declarations or notes for other changes.
## Mandatory 10-Gate Quality Rubric
Report a blocking finding whenever a pull request fails any of these gates (unless explicitly labeled by a maintainer):
1. **Single Purpose & Size:** One cohesive change within calibrated caps (<= 1,500 warn / <= 3,500 net added prod LOC, <= 25 warn / <= 50 changed files, unless labeled `approved-large-pr`; deletions never penalized).
2. **Single Source of Truth:** Binary parsers, record schemas, and core rules stay in their canonical module (`Radicle` or `OpenCw.Core`) with zero duplicate parsers or shadow fallback clones.
3. **Boundary Integrity:** Core/Simulation assemblies stay 100% free of `Godot.*` and UI dependencies, with zero new dependency cycles.
4. **No Fake Splitting:** New source files stay cohesive (<= 1,000 warn / <= 1,500 hard cap LOC) with zero artificial `partial` splits (outside source-generator targets) and zero `< 60` LOC single-use micro-helper sprawl.
5. **Zero Stubs or Dead Code:** No silent no-op stubs, empty `catch {}` blocks, commented-out code blocks, or unreachable `*_v2`/`*_old`/`*_legacy`/`*_prototype` files.
6. **High-Signal Tests Only:** New tests verify real behavior or invariants (parameterized or golden integration), never `File.ReadAllText` source-pinning, trivial getters, or mock-verifying mocks.
7. **Anti-Bloat Test Budget:** Add cases to existing subsystem test files without spawning unnecessary new test files or skipping/weakening existing tests without maintainer approval.
8. **Simplicity & Clarity:** Keep control flow flat (<= 3 nesting levels using early returns) and free of redundant "what" comments (zero inline `//` comments in added/edited C#).
9. **Warning & Suppression Hygiene:** Build cleanly with zero unjustified `#pragma warning disable`, `[SuppressMessage]`, or `NOLINT` suppressions (every suppression must name the diagnostic ID and a technical reason).
10. **Guardrail Integrity:** Leave analyzer configs, banned-symbol lists, `.pr-review/rules.md`, and CI gates intact unless explicitly flagged for `CODEOWNERS` maintainer approval.
