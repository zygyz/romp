Refactoring and improving ROMP is in progress.

### ROMP 
A dynamic data race detector for OpenMP program 

### System Requirements
Operating Systems: Linux

Architecture: x86_64

### Native development on the Linux VM

Keep one Git checkout on the x86-64 Linux VM. Use SSH for a shell or VS Code Remote - SSH to edit that same checkout. Run every command below on the VM. Keep the VM access helper and personal SSH settings outside Git.

```bash
cd "$HOME/romp"
git status --short --branch
df -h "$HOME"
```

### Standalone OMPT diagnostic

ROMP is migrating to official LLVM OpenMP and public OMPT. The first target is Debian 13's `clang-19` and `libomp-19-dev`. The historical LLVM and Dyninst forks are retained for research provenance only. See [decisions](docs/DECISIONS.md) and [VM results](docs/PROJECT_STATUS.md) for the scope and limitations.

Check package changes before installation. With both packages available, run the independent diagnostic from the checkout root.

```bash
apt-get -s --no-install-recommends install clang-19 libomp-19-dev
bash script/check-ompt.sh
```

The diagnostic needs Bash, standard Linux tools and Python 3. It builds without ROMP, Dyninst, TBB, Boost, glog or gflags. It exercises the runtime and produces no detector verdict. The script prints the log directory. See the [trace guide and compatibility matrix](docs/OMPT.md) for how to interpret the results.

To test the diagnostic itself, run the regression suite. It creates a fresh set of 80 traces in a temporary directory, checks shuffled and deliberately corrupted copies, and tests both compilers with alternate headers. It leaves existing VM logs untouched.

```bash
python3 tests/ompt/test_validation.py -v
```

### Build the detector library without Dyninst

On Debian 13, use CMake 3.20+, `clang-19`, `libomp-19-dev` and `libgoogle-glog-dev`. From the repository root, configure a separate build directory for the library and run the optional binary check.

```bash
cmake -S . -B build -DCMAKE_CXX_COMPILER=clang++-19 -DCMAKE_BUILD_TYPE=Release \
  -DROMP_BUILD_INSTRUMENT_CLIENT=OFF
cmake --build build --target romp -j4
bash script/check-library.sh build/RompLib/libromp.so
```

The output is `build/RompLib/libromp.so`. The check uses `nm` and `ldd -r` to verify the two C entry points and check for unresolved symbols, missing libraries and Dyninst dependencies. The client remains enabled by default for full builds. Disabling it skips all Dyninst discovery. Instrumented race verdicts require the integration check below.

### Full detector integration (pending migration)

The existing native check requires CMake 3.20+, C++17, LLVM OpenMP, development packages for Boost, glog, gflags and TBB, and a selected Dyninst release with parallel parsing disabled. See [architecture](docs/ARCHITECTURE.md). Once the detector supports this runtime, set `DYNINST_PREFIX` to the release installation and run the integration check. It creates a fresh directory under `~/.cache/romp` or `ROMP_CHECK_ROOT`.

```bash
ROMP_CLANG=clang-19 bash script/check-native.sh "$DYNINST_PREFIX" /usr/lib/llvm-19
```

The check builds ROMP, verifies library paths, rewrites a two-thread program and runs two separate processes. Shared writes should produce `data race found:`. Disjoint writes should produce `data race not found`. A missing, repeated or contradictory verdict, a failed process, a missing completion marker or a timeout fails the check. It does not validate dispatch events or establish benchmark accuracy.

## Historical research environment

The procedures below document earlier experiments, including site-specific modules, source builds and optional patched line mapping. They are superseded by the native migration plan above.

### Historical Spack setup

The original installation procedure follows for reference. Review the paths before use. The legacy `install.sh` deletes the existing `build/` and `install/` directories.

1. Install `spack`

* For the installation of Spack, please refer to the guide in Spack project readme. 

2. Install environment module
* We use environment module to manage environment variable settings. Section 'Bootstrapping Environment Modules' in link http://hpctoolkit.org/software-instructions.html#Building-a-New-Compiler provides a guide to installing environment module.

3. Setup spack configuration for environment modules
* Spack treats each software it manages as a module. A module contains package and modulefile. Package contains all the compiled binaries of the software. Modulefile is for environment module to setup the environment variables of the software such as LD_LIBRARY_PATH. Do the following steps to tell spack where to put packages and modulefiles. Usually packages and modulefiles are under the same directory. Suppose we use /path/to/spack/Modules as the directory:

* edit config.yaml in $HOME/.spack:

```
config:
  install_tree: /path/to/spack/Modules/packages
  module_roots:
    tcl: /path/to/spack/Modules/modules
```

* edit modules.yaml in $HOME/.spack:

```
modules:
   enable:
    - tcl 
```
One can replace `tcl` with `lmod` depending on which interpreter the system uses to manage modulefiles. 

3. Install gcc 
* Before installing using spack, it is important to make sure your system has a clean environment variable setting.
This can be done by `printenv | grep PATH`. We use gcc 11.2.0. Intall it by:
```
spack install gcc@11.2.0
```
4. Using gcc 11.2.0 for all builds
* To ensure all packages are built using the same compiler, do the following steps:
  * After installation of gcc, you will find a directory in /path/to/spack/Modules/modules, suppose it is called system-arch. If the gcc is compiled by gcc 4.8.5, You can also find the gcc module in this directory, suppose it is called gcc-11.2.0-gcc-4.8.5-somehash Do the following steps:
```
module use /path/to/spack/Modules/modules/system-arch
module load gcc-11.2.0-gcc-4.8.5-somehash
```
  * Tell spack to add gcc 11.2.0 into available compilers:
```
spack compiler find
```
  * Tell spack to use gcc 11.2.0 to build the rest of all software by editing $HOME/.spack/packages.yaml:
```
packages:
  all:
    compiler: [gcc@11.2.0]
```
5. Install dependent packages
* glog
  ```
  spack install glog 
  ```
* dyninst
  ```
  spack install dyninst@12.0.0~openmp
  ``` 
* hwloc
  ```
  spack install hwloc 
  ```
3. Setup environment varibales for building ROMP 
* We need environment variables setting for several dependent packages (gflags, intel-tbb, boost etc.). The exact name for each package can be found using `module avail` command. Please take a look at the env_setup.sh file for your reference. Remember to replace each module load commend with your system's settings in env_setup.sh

4. Build makefiles using cmake
* Suppose ROMP is located in `/home/to/romp`
  ```
   cd /home/to/romp
   source ./env_setup.sh
   ./install.sh
  ```
### About llvm-openmp library
* One can build llvm-openmp library from source. The llvm-openmp library is now a part of llvm-project.
We use clang to build the openmp run time library. So we first build clang from source. 

 1. git clone https://github.com/llvm/llvm-project.git
 2. Build and install clang. We use 14.0.6 release. 
   ```
   cd /path/to/llvm-project 
   cmake -S llvm -B build -G "Unix Makefiles" -DLLVM_ENABLE_PROJECTS="clang" -DCMAKE_INSTALL_PREFIX=/path/to/llvm-project-install -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_CXX_COMPILER=g++ -DCMAKE_C_COMPILER=gcc 
   cd build 
   make install 
   ```
 3. Suppose llvm-project is located in `/path/to/llvm-project`
   ```
      cd /path/to/llvm-project/openmp
      mkdir build && cd build
      cmake -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_INSTALL_PREFIX=/path/to/llvm-project-install -DCMAKE_BUILD_TYPE=RelWithDebInfo -DLIBOMP_OMPT_OPTIONAL=ON ..
      make && make install
   ```
 3. Now we get the `libomp.so` library installed in `/path/to/llvm-project-install` directory. 
 4. Set up LD_PRELOAD environment variable `export LD_PRELOAD=/path/to/llvm-project/install/lib/libomp.so`. This makes sure this version on libomp.so is used. 
### Running ROMP 
#### Setup environment variables so that we can run ROMP. 
1. Load the following modules into environment variables. Remember to replace contents in env_setup.sh with your own system settings.
 ```
  source ./env_setup.sh
 ```
It is possible that various verions/variants of dyninst are installed in your system. For example, hpctoolkit requires a variant of dyninst that supports parallel parsing using OpenMP, while ROMP requires a variant of dyninst that turns off this parallel parsing feature. It is important to make sure the correct version/variant of dyninst is used by ROMP. To check this, one can run 
```
spack spec -l hpctoolkit
``` 

2. Export `DYNINSTAPI_RT_LIB` and `ROMP_PATH`
* It is required by dyninst to set environment variable DYNINSTAPI_RT_LIB. Make sure one uses the correct version of dyninst using the method described above. 

```
export DYNINSTAPI_RT_LIB=`spack location --install-dir dyninst/jmaisrn`/lib/libdyninstAPI_RT.so
```
ROMP's instrumentation client needs to know where ROMP library is located. This is done by setting environment variable ROMP_PATH. Depending on the ROMP installation method:
```
export ROMP_PATH=/path/to/romp/install/lib/libromp.so
```
3. Export `CMAKE_PREFIX_PATH`
`CMAKE_PREFIX_PATH` allows cmake to find header files of custom installed OpenMP library 
```
export CMAKE_PREFIX_PATH=/path/to/llvm-project-install/:${CMAKE_PREFIX_PATH:-}
```
 
#### Compile and instrument a program
* suppose an OpenMP program is `test.cpp`
1. compile the program so that it links against the openmp runtime library
```
clang++ -g -fopenmp -lomp test.cpp -o test
```
* it is possible that linker wants to find `libomp.so.5` but the spack installed lib only contains `libomp.so`. In this case, create a symlink `libomp.so.5->libomp.so` yourself

2. instrument the binary
* use dyninst instrument client `InstrumentMain` to instrument the binary
```
InstrumentMain --program=./test
```
* this would generate an instrumented binary: `test.inst`
3. check data races for a program 
* The historical `ROMP_REPORT_LINE` option has been removed.
* ~~(optional) turn on on-the-fly data race report
```
export ROMP_REPORT=on
```
when enabled, once a data race is found during the program execution, it is reported. Otherwise,
all report would be generated after the execution of the program
* (optional) use word level granularity check.
```
export ROMP_WORD_LEVEL=on
```
when enabled, ROMP performs data race checking at word level granularity. e.g., if a memory access 
includes x bytes, ROMP checks ceil(x/4) words. 

* run `test.inst` to check data races for program `test`


## AI-Assisted Development

ROMP originated as a doctoral research project. Its original race detection algorithms, technical architecture, and research contributions predate the introduction of generative AI into the project.

Since December 2026, ROMP has adopted a human-led, AI-native engineering workflow to support its modernization and continued development.

### Roles and Responsibilities

- **Project maintainer (Yizi Gu):** Technical direction, algorithm design, architectural decisions, code review, correctness assessment, and release approval.
- **ChatGPT:** Research, architecture exploration, technical analysis, development planning, and engineering tradeoff discussions.
- **Codex:** Software implementation, refactoring, debugging, regression testing, performance benchmarking, and technical documentation.

### Authorship and Transparency

The project aims to maintain transparent attribution of human and AI contributions. Changes implemented entirely by Codex are intended to be attributed to a dedicated AI engineering identity, `romp-codex[bot]`. Jointly implemented changes use appropriate shared authorship.

AI-authored changes are subject to human review and approval through pull requests before integration into shared development branches.

### Engineering Principles

AI-generated implementations must satisfy the same engineering standards as human-written code.

Technical decisions must be grounded in sound reasoning and reproducible empirical evidence.

Correctness, performance, and compatibility must be validated through appropriate testing and benchmarking.

Experimental results, known limitations, and unresolved issues must be documented accurately.

Original research contributions must remain distinguishable from subsequent AI-assisted development.

The objective is to combine human technical expertise with AI engineering capabilities to produce reliable, maintainable, and reproducible systems software.

For development guidelines, see [AGENTS.md](AGENTS.md).
