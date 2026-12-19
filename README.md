# v32cs

**English** | [Español](README.es.md) | [Français](README.fr.md) <!-- langlinks -->

v32cs is C# for the Vircon32 console. The `v32cs` command turns `.cs` files into C, and v32cc
(`--hosted`) and v32as take it the rest of the way, as with V32BASIC. Classes, interfaces,
structs, enums, properties, generics, delegates and lambdas, events, switch expressions and
patterns, string interpolation, and `List`, `Dictionary`, `Queue`, `Stack` and `StringBuilder`
work as in C#. The `Vircon32` namespace reaches the console: textures and sprites, the
gamepads, sounds, V32SYNTH music, the frame timer and the memory card.

Like v32c++, it keeps the costly parts behind switches: nothing is garbage collected unless you
build with `--alloc=gc` (or use an arena, `--alloc=arena`), and exceptions are off unless you
build with `--exceptions`. The default is objects that live until `v32.Delete`, and a `throw`
that stops the program with its message.

Version: `20261219-dev` (see "Status" below).

```sh
make                                     # bin/v32cs
bin/v32cs hello.cs                       # hello.c
bin/v32cs hello.cs -o hello.vbin         # runs v32cc --hosted and v32as too
bin/v32cs game.cs -o obj/game.vbin --rom-xml=obj/game.xml   # packrom's definition, Make.sh and Make.bat
./Make.sh                                # the whole cartridge: bin/game.v32
make check                               # tests/run.sh: needs v32cc, v32as, v32sim (also beside it, as in v32tools)
make version [VERSION=YYYYMMDD-dev]      # show the version, or set it everywhere
make archive                             # ../v32cs-project-YYYYMMDD.zip
```

```csharp
#title "hello"
using System;
using System.Collections.Generic;

static class Program
{
    static void Main()
    {
        var names = new List<string> { "Ann", "Bo" };
        foreach (var n in names)
            Console.WriteLine($"Hello, {n}!");
    }
}
```

## How it fits the toolchain

| step | tool | what |
|---|---|---|
| 1 | `v32cs` | `.cs` files -> one `.c` (the program and the library it uses, then `#include "csrt.c"`) |
| 2 | `v32cc --hosted -I <runtime dir>` | `.c` -> `.asm` |
| 3 | `v32as` | `.asm` -> `.vbin` |
| 4 | `packrom` | `.vbin` (and textures and sounds) -> `.v32` cartridge |

`-o x.asm` or `-o x.vbin` runs steps 2 and 3 for you (v32cc and v32as from `$V32CC`/`$V32AS`,
beside `v32cs`, or `PATH`). With `-g`, `#line` markers carry the C# lines into v32cc's debug
information, so v32sim and v32prof report `game.cs:LINE`. Cartridge lines (`#title`,
`#version`, `#saveid`, `#texture`, `#sound`, `#tone`) work as in v32cc and V32BASIC.

## The documents

- [docs/SUBSET.md](docs/SUBSET.md): "C# for Vircon32", the language: what works, what works
  differently (one 32-bit word per value, `double` is `float`), and what is left out (LINQ,
  async, reflection, nullable value types, tuples).
- [docs/USAGE.md](docs/USAGE.md): the command, a game's frame loop, memory in a game,
  debugging, the memory card, music, the tests.
- `man v32cs`: the options.

This README, [docs/USAGE.md](docs/USAGE.md), [docs/SUBSET.md](docs/SUBSET.md) and the manual page are
also in Spanish and French (`README.es.md`, `README.fr.md`, `docs/*.es.md`, `docs/*.fr.md`,
`man/es/man1`, `man/fr/man1`); `make test` checks that the translations keep the English pages'
headings and code blocks. CHANGELOG.md is English only.

## Costs that are opt-in or opt-out

- **Memory**: `--alloc=malloc` (default) frees on `v32.Delete` (which calls `Dispose()`, so a
  `List` frees its storage too); `--alloc=arena` frees everything since a mark at once;
  `--alloc=gc` adds a mark-and-sweep collector. v32cs warns about strings built in a loop that
  nothing frees.
- **Exceptions**: off; `--exceptions` adds a setjmp handler stack. `finally` and `using` work
  either way.
- **Checks**: array bounds are checked (`--no-bounds-check` drops them); integer division by
  zero is always checked, because the hardware would halt; null is checked where the hardware
  would not catch it (`--null-checks` checks every access).
- **Generics** are expanded per type, as C++ templates are: fast, at some cost in code size.
- **`long`** is 64-bit (v32cc's `--long-long=64`, passed only when the program uses it).

## Build and install

You need a C99 compiler and `make` (`gmake` on the BSDs); v32cs uses nothing but the C library.

```sh
make                      # bin/v32cs
make check                # the tests (needs v32cc, v32as, v32sim; V32CC, V32AS, V32SIM name them)
make test                 # the same when they are found, else only the translation to C
make install              # to your home folder: ~/bin/v32cs, ~/share/v32cs/lib, ~/man
make sysinstall           # to /usr/local, in the v32tools layout (sudo as needed)
make uninstall            # remove the home-folder install (sysuninstall: the /usr/local one)
make dist                 # v32cs-VERSION-OS-ARCH.zip, laid out for the v32tools folder
```

`make sysinstall` puts `v32cs` in `/usr/local/bin`, the run time and the library in
`/usr/local/Vircon32/v32tools/include/v32cs`, the docs in `/usr/local/Vircon32/v32tools/docs/v32cs`
and the manual page in `/usr/local/share/man` (`SYSPREFIX=` names another prefix; `DESTDIR=`
stages it). `DEST_LANG=es` or `DEST_LANG=fr` (default `en`) installs the documents and the manual
page in Spanish or French, under the usual names: `sudo make sysinstall DEST_LANG=es`. CMake installs
the translated pages beside the English ones (`man/es/man1`, `man/fr/man1`, `README.es.md` ...).

CMake does the same:

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build    # the full suite only when v32cc, v32as, v32sim and python3 are found
sudo cmake --install build
cmake --build build --target uninstall
```

The zip from `make dist` unpacks into the v32tools folder (`/usr/local/Vircon32/v32tools`, or
`C:\Program Files\Vircon32\v32tools`): `v32cs`, `include/v32cs/` with the run time and the
library, `LICENSE` and `docs/v32cs/`. The program finds its run time beside itself;
`v32cs --print-runtime-dir` shows where (`V32CS_LIB` names another).

v32cs needs v32cc 20261219-dev or later (`--long-long=64`, `<v32synth.h>`, hosted malloc and free,
asm blocks with labels).

## Status

Early, but used for a whole game (Embers of Qasira, an RPG): the subset in [docs/SUBSET.md](docs/SUBSET.md) works end to end and is tested
in v32sim (`make check`: 31 checks). Next, in about this order: local
functions, nullable value types, tuples, then a smaller run time for
programs that do not use the console text screen.

## Layout

```
src/            lex.c parse.c sema.c expr.c emit.c scripts.c main.c util.c   (the translator, C99)
inc/            v32cs.h (shared declarations), emit_int.h (the code generator's)
lib/v32cs/      csrt.h csrt.c (the run time, compiled by v32cc);
                System.cs Collections.cs Vircon32.cs (the library, in C#, read with each program)
samples/        hello.cs; catch.cs (+ gfx/, sfx/: sprites, sounds, the best score on the memory card)
tests/          run.sh, feature tests, expected screens, gfx/, sfx/, tone/,
                mkcart.py (vbin + PNGs + WAVs -> cartridge; --blank-card for v32sim -M)
tests/mancheck.sh, tests/package_test.sh   lint the manual page; test an unpacked release zip
docs/           SUBSET.md (the language), USAGE.md (the workflow); *.es.md, *.fr.md: Spanish, French
man/man1/       v32cs.1 (man/es/man1, man/fr/man1: Spanish, French)
tests/checki18n.py   the translations keep pace with the English pages (make test, make check)
CMakeLists.txt, cmake/   the CMake build
.github/        workflows: ci.yml (each push), release-builds.yml (zips for every system)
```

## License

BSD 3-Clause (see LICENSE).
