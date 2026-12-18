**v32cs** translates a subset of C# to C for the [Vircon32](https://www.vircon32.com) console. v32cc (`--hosted`) compiles the C, v32as assembles it and packrom turns it into a cartridge; `--rom-xml` also writes build scripts (`Make.sh`, `Make.bat`) that do all of that in one go.

## What it does

- **C# for a small console:** classes with single inheritance, interfaces, structs, enums, properties, generics, `List<T>`, `Dictionary<K,V>`, strings, interpolation, `foreach`, `switch` (with patterns and switch expressions), delegates, lambdas and events. `docs/SUBSET.md` lists what is in and what is left out.
- **The console:** text, textures and sprites, sound and the tone synthesizer, gamepad input, and memory card saves, through the `Vircon32` classes; cartridge lines (`#title`, `#texture`, `#sound`, `#tone`) name the assets.
- **Costs are switches:** like v32c++, there is no garbage collector and no exceptions by default. `--alloc=arena` or `--alloc=gc` choose another memory mode, and `--exceptions` turns on `try`/`catch`. Array bounds checks are on by default and `--no-bounds-check` turns them off.

## Downloads

Pick the zip for your system: `v32cs-@VERSION@-<os>-<arch>.zip`.

| System | Architectures |
| --- | --- |
| Windows | x86_64; arm64 when its (optional) build succeeded |
| macOS | x86_64 (Intel), arm64 (Apple silicon) |
| Linux | x86_64, arm64, armv7 and armv8 (Raspberry Pi) |
| OpenBSD, Haiku | included when their (optional) builds succeeded |

Each zip unpacks straight into your `v32tools` folder (`/usr/local/Vircon32/v32tools`, or `C:\Program Files\Vircon32\v32tools` on Windows). It holds `v32cs`, its run time and C# library in `include/v32cs/` (found beside the program; `v32cs --print-runtime-dir` shows where), the `LICENSE`, and under `docs/v32cs/` the README, `CHANGELOG.md`, `docs/USAGE.md`, `docs/SUBSET.md` and the manual page. Check a download against `SHA256SUMS.txt`.

v32cs itself needs nothing but the C library. To build cartridges you also need v32cc, v32as and the Vircon32 packer on your `PATH`.

To build from source: a C99 compiler and `make` (`gmake` on the BSDs), then `make`, `make check` and `make install` (to your home folder) or `make sysinstall` (to `/usr/local`); or CMake (`cmake -S . -B build-cmake && cmake --build build-cmake`).
