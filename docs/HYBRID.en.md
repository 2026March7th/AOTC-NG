# AOT-first hybrid translation runtime

[中文](HYBRID.md) · [Build and test](BUILD.en.md) · [Targeted app observations](measurements/followup-2b57d4c.tsv)

## Scope at 98cd331

ScarletNX translates ARM64 ELF text ahead of execution. A failed static build still fails the load. The default `hybrid` mode can recover missing entries in translated immutable text and translate private anonymous code created by the guest. The other three modes (`static`, `prepare`, `load-only`) do not install the dynamic dispatch and cache maintenance callbacks.

### From mapping to execution

1. Android libc, `syscall` and SVC share `bridge_dynamic_memory`. ELF images and bridge stubs remain in the reserved window. Outside it, only tracked guest `MAP_PRIVATE | MAP_ANONYMOUS` ranges can acquire guest execute permission. The host mapping of ARM words never gets the execute bit.
2. `dynamic_memory.c` splits intervals under a lock for partial permission changes, unmapping, remapping and replacement. It withdraws links before transitions, publishes new permissions and generations only after success and copies instructions without crossing a page boundary. Compilation runs outside the mapping lock.
3. `dynamic_code.inc` uses a separate ScarletNX code arena with the same `GuestFn(CPU*, pc)` ABI. Read-only snapshots contain at most 64 instructions. Writable pages use one-instruction units, committing registers, flags and PC before fetching the next word. The cache matches PC, generation and bytes. A second check after compilation detects changes during translation.
4. Each thread keeps up to 16 direct read-only targets. A matching PC and epoch allow a call to the translated function. Mapping changes or guest `IC IVAU` outside the ELF window revoke links. An arena holds up to 512 compiled units. Executing calls and threads retaining links pin old arenas. Dynamic objects never enter the persistent ELF cache.

### Evidence and limits

- The [initial build](https://github.com/2026March7th/AOTC-NG/actions/runs/51978854697) and [linked build](https://github.com/2026March7th/AOTC-NG/actions/runs/51981296564) passed on Android 16 QPR2 and 17 x86-64 emulators. The APK checks standalone ELF and in-APK libraries, querying created VMs, explicit JNI load and unload callbacks, changing permissions, crossing a page boundary and replacing the next instruction during a call. The arithmetic test made 17 dynamic calls and translated nine units. Static and load-only recorded zero. The probe invokes the unload callback explicitly. ART-driven class loader unloading remains untested.
- Writable code is checked at fetch time. This does not trap every store or reconstruct arbitrary in-flight multi-instruction AOT blocks. In-place patches to a loaded ELF, shared pages, file aliases and external executable pointers remain outside this support. Applications must synchronize concurrent writes and execution. The arithmetic fixture covers a limited set of instructions.
- Profile v4 includes `dynamic_calls` in `jit_dispatches`. The fields `jit_fills` and `jit_ms` still describe ELF recovery. Separate counters report `dynamic_builds`, `dynamic_links`, `dynamic_changes` and `dynamic_ms`. Earlier profiles leave these unknown. Dispatch counts omit direct intra-function branches and cannot measure instruction or time shares.
- [Twelve targeted apps](https://github.com/2026March7th/AOTC-NG/actions/runs/51980455265) used `2b57d4c`. Ten reached the foreground and seven resumed on each OS. WPS and Baidu Wenku resumed on both. Its v3 profiles omitted anonymous calls. Bilibili and Bilibili Comics had ANRs. Both iQIYI editions crashed on an unsupported ART call. No playback progress was observed for Fanqie Changting.

## Matched call benchmark

Each OS used one host and one emulator boot. The runner shuffled `2b57d4c` and `98cd331`. The former used the fixture from `ef86424`. Both used identical ARM64 loop and leaf instructions, 50,000 additions per round and 14 rounds per case. Values are median wall-clock nanoseconds per iteration over the last 12 rounds, including an indirect call and return.

| OS and build | static | AOT → AOT | AOT → JIT | JIT → AOT | JIT → JIT |
| --- | ---: | ---: | ---: | ---: | ---: |
| 16 QPR2 baseline | 2.534 | 2.233 | 176.686 | 2.984 | 140.565 |
| 16 QPR2 linked | 2.256 | 2.337 | 7.977 | 2.550 | 7.797 |
| 17 baseline | 6.122 | 2.402 | 105.985 | 2.621 | 130.077 |
| 17 linked | 2.212 | 2.350 | 8.022 | 2.593 | 7.817 |

All four directions use `hybrid` with diagnostics off. JIT denotes an identical copy in guest-private read-only anonymous memory. The fixture does not measure whole-program JIT, startup or writable code. The 16 QPR2 AOT-to-AOT measurement increased slightly. A single paired run cannot isolate scheduling noise or establish zero overhead in static mode. The [first script](https://github.com/2026March7th/AOTC-NG/actions/runs/51982244416) exercised only one version per OS and was excluded. The [complete rerun](https://github.com/2026March7th/AOTC-NG/actions/runs/51982861754) retains [all 280 observations](measurements/calls-98cd331.tsv).

Use a disposable x86-64 AVD container per OS with a non-root adb shell. Mount both source trees and their matching `out/` directories at the working directory and `reference/`. Run `bash tests/store/call_pair.sh` and retain the log. Replay with `python tests/store/call_bench.py docs/measurements/calls-98cd331.tsv`. For fresh data choose a new output path and supply `--logs 36.log 37.log --sha256 OLD_DIGEST NEW_DIGEST`.
