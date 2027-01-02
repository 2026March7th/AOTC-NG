# Round 9: dispatch for direct calls, system libraries and activity launch tests

[中文](round-9.md) · [Review ledger](ledger.tsv) · [Activity launch test notes](activity-test.en.md)

This branch is based on `2c4a307` (the round-eight publication) and adds three commits: `49cbc34`, `8c808d1` and `e302d8b`.

## Changes

| Commit | Reviewed content and conclusion |
|---|---|
| `49cbc34` | Enable `snx_recompiler_set_hook_direct_calls` so calls and tail branches between AOT functions also consult the dispatch table; `scripts/recompiler.patch` records the module's own `stale` map in the sparse object view so cached builds keep invalidation checks. `UNDEF_INST` diagnostics include LR. Private file-backed executable `mmap` through libc (V8 code pages) is tracked; add `stpcpy`, `wcstol`, `readdir_r`, `__cmsg_nxthdr`; resolve root-owned system libraries under `/system/lib64` and `/system/lib` in `host_file`; refresh the prebuilt. |
| `8c808d1` | `tests/dynamic_memory.c` covers tracking, instruction snapshots and raw-SVC denial for private file-backed executable mappings. |
| `e302d8b` | `g_cmsg_nxthdr` rejects length overflow (`len > UINT64_MAX - 7`) and `cmsg < msg_control`; refresh the prebuilt. |

- Direct-call dispatch: `bridge.c` sets `snx_recompiler_set_hook_direct_calls(recompiler, 1)` after creating the recompiler, so calls and tail branches in compiled code go through the dispatch table and entries withdrawn by `mprotect` are no longer reachable from compiled code. `recompiler.patch` adds `m->stale = (_Atomic uint8_t*)d->stale` in the sparse object view so cached module builds do not fail the invalidation-map check when direct-call hooks are enabled.
- Private file mappings: `dynamic_memory.c` allows `PROT_EXEC` only for libc `MAP_PRIVATE` file mappings and records the range in `replace`; raw-SVC file-backed executable or `MAP_FIXED` mappings still return `EACCES`.
- HLE symbols: `hle_libc.c` adds `stpcpy` (Linux) and `wcstol`; `hle_posix.c` adds `readdir_r` (fills the caller's 280-byte bionic `dirent` and returns the error number itself) and `__cmsg_nxthdr` (LP64 `msghdr` offsets 32/40, 8-byte alignment, NULL when less than 16 bytes remain; `e302d8b` adds the length-overflow and pointer lower-bound checks).
- System library resolution: `host_file` in `aotc.c` accepts root-owned regular files under `/system/lib64/` and `/system/lib/` that are not group/world writable, rejects paths containing `/..` and keeps `O_NOFOLLOW`; `/data/` checks are unchanged.
- Prebuilt: `prebuilt/libaotc.so` is `4cbd9972e4bc4399ca79d8e1b07005399067f7d639943452388530924f61f58a`, `prebuilt/SHA256SUMS` matches.

## Validation

- `scripts/build.sh` PASS=19; `scripts/verify_logic.py`: 24 system routes, 60 ARM64 guest libraries, manifest in sync.
- Host tests under ASan/UBSan: `static_entries`, `source_map`, `placement`, `packed_reloc`, `object_arenas`, `gles2_copy`, `format_args` and `tests/dynamic_memory.sh` all passed.
- Offline Python tests: `scripts/test_review.py` 6, `tests/store` 99, `tests/store/test_driver.py` 63 passed; `tests/device-fixture.sh` passed.

## Activity launch test (separate test, not the `tests/store` regression)

This round also ran a component-level activity launch test; method and status definitions are in the [activity launch test notes](activity-test.en.md), and per-activity results are in [activity-fa1e8cc4.tsv](../measurements/activity-fa1e8cc4.tsv). It is not the repository's `tests/store` application regression and must not be compared directly with the round 1–8 120-app results.

Summary: on the API 30 x86-64 emulator, bridge `fa1e8cc4` compared against `28fccf09` over 4113 components of 119 installable apps (`com.microsoft.office.word` fails to install on API 30 with `INSTALL_FAILED_OLDER_SDK`): launch success (`ok` + `finished`) 3106 against 3078, all-components-launching apps 29 against 29; 81 improved, 53 worsened, 37 `ok`/`finished` swaps and one ANR that became a crash (`com.lemon.lv`, `DeeplinkActivity`). Failure classification (`libsgmainso` `DaemonThread-6`, `com.le123.ysdq` missing `libjgdtc.so`, `cn.wps.moffice_eng` missing `libwlog.so` and others) and the targeted retest are in that note.
