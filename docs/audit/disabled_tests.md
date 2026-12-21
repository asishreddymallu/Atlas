> Historical record. Paths in this document are as of 2026-11-02; see [docs/ARCHITECTURE.md](../ARCHITECTURE.md) for the current layout and [docs/audit/path_mapping.md](path_mapping.md) for old to new paths.

# Disabled Tests Audit & Investigation

## Status after Phase 1c (2026-12-21, branch `fix/tests`)

**No test remains disabled.** All 5 were re-run and re-enabled: the 3 FP tests as they were, and the 2 pseudo tests after a fix to the expander.

| Test | Phase 1c outcome |
| :--- | :--- |
| `FExt_MixedHazard_H_F.mixed_gpr_fpr_hazard`, `FExt_ConvertHazard_H_F.convert_hazard` | **Re-enabled; they pass unchanged.** `6912b0c` fixed them (known_issues 76, defect 1). The FP execute path read an FP instruction's integer source from the register file, so `fcvt.s.w f1, x5` right after `addi x5, x0, 8` read 0. **Mutation check:** turning off that EX/MEM forward (`src/processor/rv5s/rv5s_forwarding.h:124`) fails exactly these two of the 42 `FExt_` tests, with x10 = 0 and x11 = 1, the values recorded below. |
| `FExt_CompareHazard_H_F.compare_hazard` | **Re-enabled; it passes unchanged.** The same commit fixed it (defect 3). `fle.s x12, f3, f12` in EX/MEM looked like a write to f12, so its result was forwarded into `flt.s x13, f12, f3`. **Mutation check:** letting a compare claim an f destination (`rv5s_forwarding.h:108`) fails only this test, with x13 = 1 as recorded. |
| `CustomPseudoManagerTest.AddPseudoInstructionAndExpandSingleLine`, `CustomPseudoManagerTest.ExpandPseudoInstructionWithMultipleExpansionLines` | **Re-enabled after fixing the expander.** With the namespace fixed (`customPseudoManager`) they compiled, but they failed for two reasons. (1) The expander returned `myadd x3, x4` and `save2 x8, x9` unchanged: the empty piece after a trailing comma counted as a malformed argument (known_issues 8, in the argument loop). (2) The expected strings had no commas, but the expander joins operands with `", "`. The strings now use `", "` and failed RED. The expander was then fixed for the use and for the template (known_issues 8, FIXED), with four new tests for it, including a double comma (`x3,,x4`) still being refused. |

Both mutations were undone before the commit.

## Status after E8 (2026-11-20, branch `feat/cache-lab`)

**5 tests remain disabled** (all `#if 0`), down from 17. Every test below was re-run.

| Test | E8 outcome |
| :--- | :--- |
| `FIVE_STAGE_VM_TEST.no_hazard_no_forwarding_test_1` | Re-enabled. Its 15 is nh-nf's result on the restored `pipeline_test_code.s` (1,2,3,5,7,9,12,15), not on `_1.s` |
| `FIVE_STAGE_VM_TEST.hazard_no_forwarding_test_1` | Re-enabled on the restored file; its 36 is the sum |
| `FIVE_STAGE_VM_TEST.no_hazard_forwarding_test`, `harzard_no_forwarding_test`, `harzard_forwarding_test` | Re-enabled; the file is restored from `58f9c8d`; each now asserts x1 == 36 (they asserted nothing) |
| `RV5StageVM_H_F_TEST.hazard_forwarding_test_1`, `RV5StageVM_H_NF_TEST.hazard_forwarding_test_1`, `RV5S_NH_F_TEST.no_hazard_forwarding_test_1` | Moved below the includes. The expectation is rewritten: x6 on a program that only writes x1 becomes x1 == 120 |
| `LRUTest.BasicEvictionOrder`, `LRUTest.AccessPromotesToMostRecent`, `LRUTest.LRUAgeingAcrossManyCycles`, `ReplacementPolicyTest.FIFOEvictsFirstInserted` | Re-enabled. The expectations were wrong: re-reading the evicted line evicts the next victim. A textbook model gives the simulator's counts. Probes reordered |
| `CustomPseudoManagerTest.*` (2) | Still disabled: they do not compile (namespace `CustomPseudoManager` vs `customPseudoManager`). Out of E8's scope |
| `FExt_MixedHazard_H_F.mixed_gpr_fpr_hazard`, `FExt_CompareHazard_H_F.compare_hazard`, `FExt_ConvertHazard_H_F.convert_hazard` | Still disabled; not re-run in E8 (FP hazard work, out of scope) |

The rest of this document is the original audit.

- **Branch**: `test/disabled-tests-audit`
- **Total Disabled Tests Investigated**: 18
- **Tests Re-enabled & Active**: 1 (`FIVE_STAGE_VM_TEST.no_hazard_no_forwarding_test_2` in `test/rv5s_test.cpp`)
- **Tests Remaining Disabled**: 17
- **Active Suite Count**: 159 tests (159/159 passing under CTest)

---

## Detailed Investigation Summary

### 1. `test/rv5s_test.cpp` (6 tests investigated)

| Test Name | Syntax | Result | Likely Reason Disabled | Proposed Fix |
| :--- | :--- | :--- | :--- | :--- |
| `FIVE_STAGE_VM_TEST.no_hazard_no_forwarding_test_1` | `// TEST` | Fails assertion | Assertion expects `x1 == 15`, but executing 12 `addi x1, x1, 10` instructions without hazard handling / forwarding produces `x1 == 40` due to pipeline stall/drain timings. | Recalculate the expected architectural register state under NHNF mode or update assembly program to match test assertion. |
| `FIVE_STAGE_VM_TEST.no_hazard_no_forwarding_test_2` | `// TEST` | **PASSES** (0.04s) | Was commented out along with the file. Passes assertion `x4 == 20` cleanly on `pipeline_test_code_2.s`. | **Re-enabled and active.** |
| `FIVE_STAGE_VM_TEST.hazard_no_forwarding_test_1` | `// TEST` | Fails assertion | Assertion expects `x1 == 36`, but executing 12 `addi x1, x1, 10` instructions under hazard detection with stalls produces `x1 == 120`. **The 36 is not arbitrary**: it is the sum `1+2+…+8` produced by the deleted `pipeline_test_code.s` (below). The test was repointed to `pipeline_test_code_1.s` and kept the old expectation. | Either restore the original asset and keep 36, or keep `pipeline_test_code_1.s` and correct the expectation to 120. Decide which program the test is meant to exercise first. |
| `FIVE_STAGE_VM_TEST.no_hazard_forwarding_test` | `// TEST` | Fails runtime | Throws `Failed to open file: ../examples/pipeline_test_code.s`. The path is quoted verbatim from `test/rv5s_test.cpp:53`; the file is not on disk, but it did exist — see **The missing `pipeline_test_code.s`** below. | Restore the file from `58f9c8d` (it is eight lines), or repoint the test. It asserts nothing, so either runs. |
| `FIVE_STAGE_VM_TEST.harzard_no_forwarding_test` | `// TEST` | Fails runtime | Same asset, quoted from `test/rv5s_test.cpp:64`. | As above. Note the test name says *no forwarding* but it constructs `RV5StageProcessorHF`, which forwards. |
| `FIVE_STAGE_VM_TEST.harzard_forwarding_test` | `// TEST` | Fails runtime | Same asset, quoted from `test/rv5s_test.cpp:75`. | As above. Note the test name says *forwarding* but it constructs `RV5StageProcessorHNF`, which does not. |

#### The missing `pipeline_test_code.s`

Three of the rows above cite a file that is not in the tree, so the citations
read like stale paths. They are not. `examples/pipeline_test_code.s` existed,
and it was a **third** program, not an early name for `pipeline_test_code_1.s` or `pipeline_test_code_2.s`:

```
added   58f9c8d  2025-10-29  "restructured the file structure"
deleted 2e37de8  2025-11-10  "feat: implement Editor class ..."
```

Its whole content, recoverable with `git show 58f9c8d:examples/pipeline_test_code.s`:

```asm
addi x1,x1,1
addi x1,x1,2
addi x1,x1,3
addi x1,x1,4
addi x1,x1,5
addi x1,x1,6
addi x1,x1,7
addi x1,x1,8
```

Eight instructions summing `x1` to **36** — which is exactly the expectation
left stranded in `hazard_no_forwarding_test_1`, and the reason that test looks
unreasonable against `pipeline_test_code_1.s` (twelve `addi x1,x1,10`, giving 120).

**The three citations cannot be resolved to `pipeline_test_code_1.s` or `pipeline_test_code_2.s` from context.**
All three tests assert nothing — they load a program, call `DebugRun()` and
end — so no expected value identifies which program was meant. The only
evidence is the path they name, and that names this file. Restoring it from
`58f9c8d` is the change that keeps every one of them honest.

---

### 2. Superseded Pipeline Tests (3 tests investigated)

| Test Name | File & Lines | Syntax | Result | Likely Reason Disabled | Proposed Fix |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `RV5StageVM_H_F_TEST.hazard_forwarding_test_1` | `test/rv5s_h_f_test.cpp:6-17` | `// TEST` | Does not compile | Precedes `#include`s and `using namespace Kites;`; asserts `ReadGpr(6) == 15` on `pipeline_test_code_1.s` which only writes to `x1`. | Superseded by refactored tests in `rv5s_h_f_test.cpp`; remove draft or re-write using `runHazardProgram`. |
| `RV5StageVM_H_NF_TEST.hazard_forwarding_test_1` | `test/rv5s_h_nf_test.cpp:6-17` | `// TEST` | Does not compile | Precedes `#include`s and `using namespace Kites;`. | Superseded by `test1` (line 38) in the same file, which is active and passing. Remove duplicate draft. |
| `RV5S_NH_F_TEST.no_hazard_forwarding_test_1` | `test/rv5s_nh_f_test.cpp:7-18` | `// TEST` | Does not compile | Precedes `#include`s and `using namespace Kites;`. | Superseded by refactored tests in `rv5s_nh_f_test.cpp`. Remove duplicate draft. |

---

### 3. Cache Policy Tests (4 tests investigated)

| Test Name | File & Lines | Syntax | Result | Likely Reason Disabled | Proposed Fix |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `LRUTest.BasicEvictionOrder` | `test/cache_policies_test.cpp:148-170` | `#if 0` | Fails assertion | `cache.getHitCount()` is 0, expected 2. Eviction in 3-way LRU evicted lines unexpectedly. | Audit line replacement order and hit tracking for 3-way LRU configuration. |
| `LRUTest.AccessPromotesToMostRecent` | `test/cache_policies_test.cpp:173-199` | `#if 0` | Fails assertion | `cache.getHitCount()` is 2, expected 4. Re-access hit promotion did not prevent line eviction. | Audit LRU promotion logic on read hits. |
| `LRUTest.LRUAgeingAcrossManyCycles` | `test/cache_policies_test.cpp:282-313` | `#if 0` | Fails assertion | `cache.getHitCount()` is 20, expected 22. | Audit cycle-aging metric in LRU replacement policy engine. |
| `ReplacementPolicyTest.FIFOEvictsFirstInserted` | `test/cache_test.cpp:372-386` | `#if 0` | Fails assertion | `cache.getHitCount()` is 1, expected 2. Intermediate read of 0x00 touched way before eviction. | Align test expectation with 2-way FIFO hit semantics or fix FIFO queue index tracking. |

---

### 4. Custom Pseudo Instruction Tests (2 tests investigated)

| Test Name | File & Lines | Syntax | Result | Likely Reason Disabled | Proposed Fix |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `CustomPseudoManagerTest.AddPseudoInstructionAndExpandSingleLine` | `test/pseudo_inst_test.cpp:39-55` | `#if 0` | Does not compile | Calls `CustomPseudoManager::...` (capital C), but the declared namespace is `customPseudoManager` (lowercase c). | Change `CustomPseudoManager::` to `customPseudoManager::`. |
| `CustomPseudoManagerTest.ExpandPseudoInstructionWithMultipleExpansionLines` | `test/pseudo_inst_test.cpp:57-73` | `#if 0` | Does not compile | Calls `CustomPseudoManager::...` (capital C), but the declared namespace is `customPseudoManager` (lowercase c). | Change `CustomPseudoManager::` to `customPseudoManager::`. |

---

### 5. Floating Point Hazard Forwarding Tests (3 tests investigated)

| Test Name | File & Lines | Syntax | Result | Likely Reason Disabled | Proposed Fix |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `FExt_MixedHazard_H_F.mixed_gpr_fpr_hazard` | `test/rv5s_f_extension_test.cpp:329-334` | `#if 0` | Fails assertion | `ReadGpr(10)` is 0, expected 16. | Hazard forwarding unit in HF mode does not properly forward values between FP and integer registers. |
| `FExt_CompareHazard_H_F.compare_hazard` | `test/rv5s_f_extension_test.cpp:372-381` | `#if 0` | Fails assertion | `ReadGpr(13)` is 1, expected 0. | Hazard forwarding unit in HF mode does not handle FP compare-after-compute dependencies correctly. |
| `FExt_ConvertHazard_H_F.convert_hazard` | `test/rv5s_f_extension_test.cpp:500-506` | `#if 0` | Fails assertion | `ReadGpr(10)` is 0 (expected 24); `ReadGpr(11)` is 1 (expected 25). | Forwarding paths across format conversion instructions (`fcvt`) in HF mode need implementation. |
