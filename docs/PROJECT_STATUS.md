# ROMP project status

## VM handoff • 2026-12-25

**Next step** — install the [native dependencies](ARCHITECTURE.md) and reproduce the Dyninst 12.0.0 baseline with the patched `romp-mod` runtime. Follow the [native build guide](../README.md#native-development-on-the-linux-vm). Keep the compiler, runtime and inputs fixed for the separate Dyninst 13.0.0 trial.

### Modernization bootstrap

- The VM checkout at `$HOME/romp` is on `feature/modernization-bootstrap`. The new `develop` branch starts at the original `master` revision `4ea4ad5b241bdc1e7ee09337e991449c2483f82c`.
- The bootstrap adds project guides, a native build and test driver, and a two-thread smoke fixture. It updates the README and copyright year. Detector code and MIT license terms are unchanged.
- Debian 13.8, Linux 6.12.122+deb13-cloud-amd64, x86-64, four Intel Xeon Platinum 8581C vCPUs, 39 GiB free on the checkout filesystem. GCC and G++ 14.2.0, CMake 3.31.6.
- The reference Dyninst and OpenMP prefixes are absent. Clang, Dyninst, LLVM OpenMP and development packages for Boost, glog, gflags and TBB were not found in the VM dependency check.

### Checks on the VM

- `bash -n script/check-native.sh` and `git diff HEAD --check` passed.
- Built `tests/romp-smoke.c` with `gcc -O0 -g -Wall -Wextra -Werror -fopenmp`. With `OMP_NUM_THREADS=2 OMP_DYNAMIC=FALSE`, both `shared` and `disjoint` printed their completion markers. Invalid input returned 2 and `OMP_THREAD_LIMIT=1` returned 3 as expected. These runs used GCC OpenMP without instrumentation.
- The native driver stopped at the missing `$HOME/opt/dyninst-12.0.0` prefix before configuring CMake. No detector verdicts or performance measurements are available on this VM. The previous environment reported a race only for shared writes with Dyninst 12.0.0.

## Known issues

- `.github/workflows/ccpp.yml` does not run on PRs targeting `develop` and references missing `tests/simple-omp.cpp` and `tests/ci/ci-tests.sh`. `env_setup.sh` pins site-specific modules.
- A missing comma after `qs` breaks `script/benchmark_config.py`. `script/test-harness.sh` expects external DataRaceBench files. The checkout includes OmpSCR and the smoke fixture.
- `RompLib/src/Callbacks.cpp` aborts on `ompt_work_workshare` and `ompt_work_distribute`.

## Open questions

- `TaskDependenceGraph::addDependence` stores only the first task per variable. Does it miss edges for three siblings with `in`, `out`, then `in` on that variable?
- Can concurrent checks race on the non-atomic `gDataRaceFound` flag?

## Native baseline checklist

- [ ] Record installed dependency versions, patches, compiler flags and installation prefixes.
- [ ] Run `script/check-native.sh` with Dyninst 12.0.0 and `romp-mod`. Record the printed log directory and both two-thread verdicts below.
- [ ] Repeat with Dyninst 13.0.0 in its own prefix. Verify the loaded libraries and compare both results before changing the default.

| Case | Expected output | 12.0.0 | 13.0.0 |
| --- | --- | --- | --- |
| Shared writes without synchronization | `data race found:` | Pending | Pending |
| Disjoint writes | `data race not found` | Pending | Pending |
