# Source review and crash evidence

[中文](README.md) · [Inventory](inventory.tsv) · [Review ledger](ledger.tsv) · [0xc cases](../measurements/fault-0xc.tsv)

[Round 9 dispatch for direct calls, system libraries and activity launch tests](round-9.en.md) · [Activity launch test notes](activity-test.en.md) · [Round 8 apps, code pages and hybrid cache](round-8.en.md) · [Round 7 ANR threads, PDF preview and cache comparisons](round-7.en.md) · [Round 6 ART diagnostics, startup stalls and PDF preview](round-6.en.md) · [Round 5 taps, feature assertions and preparation](round-5.en.md) · [Round 4 apps, four-way timings and candidate rollback](round-4.en.md) · [Round 3 file calls and app results](round-3.en.md) · [Second round and cache measurements](round-2.en.md) · [First review, application regression and four-way benchmarks](round-1.en.md)

The inventory covers every staged path except itself. The source denominator includes the engine, scripts, tests and workflows. Data, packaging, binaries and documentation have separate totals. Deleted files receive no credit. Upstream ScarletNX files fetched at build time need a separate review.

Each ledger row identifies the exact Git blob and commit, inclusive line intervals, a finding, a fix if any and regression evidence. Overlapping intervals count once. An edit invalidates credit for the entire file until re-reviewed. The checker verifies the accounting. Review quality still depends on the reviewer.

History verification requires a commit reachable from HEAD and a matching blob at the recorded path. Objects available only on another branch or in a local object database do not qualify. The PR package job verifies history and reports a stale inventory separately as a warning.

We linked 76 records to identical files in the main history. [Unverified records](unverified-history.tsv) retain the original data outside the count. The 690-line driver snapshot could not be located on main. The 695-line version has its own record.

Stage the changes and ledger before regenerating the inventory. Omit `--verify-history` in shallow clones that lack the cited revisions.

```sh
python3 scripts/test_review.py
python3 scripts/review.py --write --verify-history
git add docs/review/inventory.tsv
python3 scripts/review.py --check --verify-history
```

## Findings

The [original assignment](../../tests/store/daily120.tsv) ran each package on one OS. In the [baseline](https://github.com/2026March7th/AOTC-NG/actions/runs/50638656236), 84 of 120 opened. Only 39 resumed in the original process without a crash or ANR. Five of those showed a visual change after a feature tap. Playback was unconfirmed.

The 24 matching tombstones from 23 packages have the same last successful load on the faulting thread, `libmsaoaidsec.so`. The mapping name alone cannot establish compiler origin. [Instruction maps](https://github.com/2026March7th/AOTC-NG/actions/runs/50650558041) show static code at +0xedb0 in two cases and +0xe1e4 in one. A [trace](https://github.com/2026March7th/AOTC-NG/actions/runs/50651589196) recorded a failed memory allocation before the null-based load. Six [experimental runs](https://github.com/2026March7th/AOTC-NG/actions/runs/50653247363) reached an unsealed mapping and failed with `NO_CODE`. None qualifies as a fix.

A [Bilibili freeze](https://github.com/2026March7th/AOTC-NG/actions/runs/50649093540) showed roughly 17.47 seconds of cumulative compilation with only 2.45 microseconds waiting on the compiler lock. Prioritize startup preparation over lock splitting for this case. [Media tests](https://github.com/2026March7th/AOTC-NG/actions/runs/50652496856) still showed an ART stack output call crossing incompatible ABIs. Cache hits do not establish correct playback.

Next reviews cover relocation, JNI, threading, graphics, media and dependency provenance. Repeat the same signed packages and system images for each fix.
