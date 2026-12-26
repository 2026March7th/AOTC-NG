# Round 4 · Large static objects and file descriptors

[中文](round-4.md) · [Previous round](round-3.en.md) · [Hybrid runtime limits](../HYBRID.en.md)

Runtime `27df6ec` ships in `5e544be`. The [Android 16 QPR2 and 17 build and probes](https://github.com/2026March7th/AOTC-NG/actions/runs/52008031077) passed. All 103 packaged files were checked individually. Archive SHA-256 is `b86cc56a86a72da20b6bd0644b70e458b97c19911ad00680336f9663228821f1`, bridge SHA-256 is `1dea710dd456d740d665a931e380eaf8feb6a5ffa8930f3339ecec923bdd0f42`.

## Static object capacity

The [earlier preparation trial](../measurements/prepare-7d54892.tsv) filled the 1,310,720 KiB code region while loading Amap's `libamaphorus.so` on both images. In `a2b98b2`, the ScarletNX loader detects code, read-only data or data exhaustion before writing. Only a capacity error on a private Android x86-64 object triggers a single retry. A new arena loads its own runtime and the same objects with a separate 2 GiB virtual reservation for x86-64 relative addressing. Prior entries remain live. Fork handling unshares each arena and the last module releases them all. A single object must still fit one arena. Resident modules can increase address space and memory use.

- [Build and unit tests](https://github.com/2026March7th/AOTC-NG/actions/runs/52005963857) include capacity handling, failure propagation, candidate cleanup and multi-arena ownership under ASan and UBSan.
- [Amap on devices](https://github.com/2026March7th/AOTC-NG/actions/runs/52006731572) used `a2b98b2`. Each image ran one fresh install per preparation setting in random order. In [four observations](../measurements/prepare-a2b98b2.tsv), both preparations completed in 107,968 and 35,996 ms respectively. Cumulative in-app static compilation fell from 55,206.368 to 2.922 ms and 54,411.232 to 1,659.788 ms. Both prepared launches still hit ANRs. These counters cannot establish an end-to-end startup improvement. On the first image the main thread waited for a mutex in `linker_symbol`.
- The test-only manifest covers 33 observed startup sequences. Other apps launch normally. The runtime does not select execution paths by package name.

## Direct file calls

[QQ Music 21.0.7.8 diagnostics](https://github.com/2026March7th/AOTC-NG/actions/runs/52005899671) recorded ARM64 call 56 returning `ENOSYS` before `libmer.so` closed a null stream on both systems. Raw SVC and bionic `syscall()` now support `openat` and `close`, using the existing ARM64 flag conversion. The OS enforces permissions. The bridge neither suppresses a null stream close nor manufactures a descriptor.

The first test assumed the app could open the `/dev` directory. An [independent comparison](https://github.com/2026March7th/AOTC-NG/actions/runs/52007917474) confirmed libc and direct calls returned `EACCES` on both images. The final probe uses an app-private temporary file and checks relative opens, device and inode, descriptor flags, negative errors and errno. The [preliminary app pair](https://github.com/2026March7th/AOTC-NG/actions/runs/52007455838) timed out on 16 QPR2 with an incomplete log. On 17 the unprepared run hit an ANR and the prepared run lost focus. A foreground window alone cannot establish functional success.
