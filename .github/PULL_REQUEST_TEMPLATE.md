## Summary
<!-- What changed and why, in a few sentences. Link the goal or issue. -->

## Testing
<!-- What you ran, and what CI covers. -->

## 10-Gate Coding Quality Baseline
- [ ] 1. Single purpose and size: one task off `main`; net added prod LOC under 1,500 (hard cap 3,500 without `approved-large-pr`) and at most 25 changed files
- [ ] 2. Single source of truth: no duplicated logic, constants, schema or config
- [ ] 3. Boundary integrity: no new cross-layer shortcuts between Radicle, the PET native host and the web UI
- [ ] 4. No fake splitting: no new `partial class` splits, micro-files or `_v2`/`_old`/`_legacy`/`_prototype` copies
- [ ] 5. Zero stubs or dead code: no `TODO: implement`, empty `catch {}` / `catch (...) {}` or unused code
- [ ] 6. High-signal tests only: no source-text asserts, `Assert.True(true)`, `EXPECT_TRUE(true)`, skipped or `DISABLED_` tests
- [ ] 7. Anti-bloat test budget: added test LOC within 1.5x added prod LOC and at most 3 new test files, or labeled `test-backfill`
- [ ] 8. Simplicity and clarity: the simplest design that works; new or edited source files stay under 1,000 lines
- [ ] 9. Warning and suppression hygiene: every `#pragma warning disable` or `NOLINT` names its diagnostic ID and a reason
- [ ] 10. Guardrail integrity: no weakening of CI, analyzers, `CODEOWNERS` or this template
