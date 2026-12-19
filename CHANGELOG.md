# v32cs changes

Newest first. The version string is `V32CS_VERSION` in `inc/v32cs.h` (`v32cs --version`).

## 2026-12-19 (version `20261219-dev`; what an RPG asked for)

Found and added while writing Embers of Qasira, a game of about 3000 lines of C#.

New:

- Iterators: methods with `yield return` and `yield break` that return `IEnumerator<T>` or
  `IEnumerable<T>`, generic and recursive ones too. The locals live in the iterator's object and a
  step is a jump, so a step allocates nothing. `yield` in `try`, `using`, lambdas, properties and
  struct methods is reported.
- `-O1`, `-O2`, `-O3`, `-Os` and `--opt`: the `.asm` or `.vbin` goes through v32opt.
- With `-O2` and `-O3` an array index is checked in the code itself, and only a failing check calls
  the run time; the functions that throw are marked `noreturn` and `cold` for v32opt. Together
  with v32cc and v32opt `20261219-dev`, which can now keep variables in registers across such a
  check, a checked array read costs 26 cycles instead of 41.
- `out _` and `out var _`.
- `Video.DrawTiles` (a tile layer in one call), `Video.DefineRegionMatrix`, `Synth.VolumeMusic`,
  `Synth.VolumeSfx`, `v32.GCIdle`, `v32.GCCount`.

Faster:

- The collector: its inner loop is assembly, and it no longer reads strings, arrays of numbers,
  objects without reference fields, or the scratch memory. A test with 2000 live blocks and a
  40000-word table went from 2.4 million cycles (ten frames) to 0.17 to 0.34 million.
- Array initializers of constants (numbers, enums, strings) are tables in ROM, copied at once,
  instead of an assignment for each element.
- `foreach` over a `List<T>` reads its storage: 24 cycles an item instead of 91.

Fixed:

- `#version "1.0"` reached the ROM definition as `""1.0""`, which is not valid XML.
- `c ? 0xFF0000FF : 0xFF00FF00` was a `uint` and could not be given to an `int`, though each of
  the two could.

Docs:

- Spanish and French: README.es.md, README.fr.md, docs/USAGE.es.md, docs/USAGE.fr.md,
  docs/SUBSET.es.md, docs/SUBSET.fr.md and `v32cs(1)` in man/es/man1 and man/fr/man1.
  `make install DEST_LANG=es|fr` installs them under the English names; CMake installs them beside
  the English ones; `make dist` packs all three languages. `make version` stamps the translated
  man pages (their dates in the language's form) and README Version lines. `tests/checki18n.py`
  (`make i18ncheck`, also run by `make test` and `make check`, and a ctest) checks that the
  translations keep the English pages' language line, headings, code blocks and links;
  `make mancheck` lints the translated pages too.
- `make test` without v32cc, v32as and v32sim translates tests/checks.cs with `--exceptions`, as the
  full suite does (it failed for want of it).

## 2026-12-18 (version `20261218-dev`; the first round)

A C# to C translator for v32cc, after the C# part of the feasibility study, laid out like
V32BASIC.

- The translator: a hand-written lexer and recursive-descent parser, a type checker and a C
  emitter (`src/`), with `#line` markers to the `.cs` sources so v32sim and v32prof report C#
  lines. Several `.cs` files make one program.
- The language (docs/SUBSET.md): classes with single inheritance, abstract, virtual and
  sealed members, static members and constructors; interfaces (generic ones too); structs by
  value; enums; properties, auto-properties and indexers; operator and conversion overloads;
  generic classes, structs, interfaces and methods with constraints and type inference,
  expanded per instantiation; `ref`, `out`, `params`, optional and named arguments; delegates,
  `Action`, `Func`, `Predicate`, `Comparison`, method groups, lambdas with captured locals, and
  events with `+=`, `-=` and `?.Invoke`; `foreach`, `switch` on strings and enums with
  `goto case`, switch expressions, and type, relational, `and`/`or`/`not` and `var` patterns
  with `when`; `is`, `as`, `??`, `??=`, `?.`, `nameof`, `typeof(T).Name`, `sizeof` in words;
  string interpolation with alignment and formats, `string.Format` with a constant format;
  `#if`, `#define` and the rest of the preprocessor.
- What is left out is reported by name: LINQ and query expressions, `async`, `yield`,
  reflection, `dynamic`, nullable value types, tuples, local functions, records, `unsafe`,
  finalizers, default interface methods.
- The library, in C# (`lib/v32cs/*.cs`, read with each program): `Object`, `String` and its
  methods, the number types' `Parse`, `TryParse` and formats, `Math`, `Random`, `Array`,
  `Console` (an 80x24 text screen; `ReadLine` from a v32kbd keyboard), the common exceptions,
  `List`, `Dictionary`, `Queue`, `Stack`, `StringBuilder`; and `Vircon32`: `Video`, `Color`,
  `Gamepad`, `Audio`, `Time`, `Synth` (V32SYNTH), `MemoryCard`.
- The run time (`lib/v32cs/csrt.h`, `csrt.c`): objects with type descriptors, virtual tables and
  interface tables; strings; bounds-checked arrays; boxing; delegates with any number of
  handlers; exact float printing (the shortest text that reads back, as .NET prints it).
- Memory, as in v32c++: `--alloc=malloc` (default; `v32.Delete` calls `Dispose()` first, so a
  collection frees its storage), `--alloc=arena` (`v32.ArenaMark`, `v32.ArenaRelease`) and
  `--alloc=gc` (a mark-and-sweep collector; `--heap-words`, `--gc-threshold`). A warning for
  strings built in a loop that nothing frees (`-Wno-alloc`).
- Exceptions, as in v32c++: off by default (`throw` and the run-time checks stop the program
  with the message; `try`/`catch` is an error naming the option; `finally` and `using` still
  run); `--exceptions` for a setjmp handler stack. Integer division by zero is always checked.
- Cartridge lines like v32cc's and V32BASIC's: `#title`, `#version`, `#saveid`, `#texture NAME
  "file.png"`, `#sound NAME "file.wav"`, `#tone NAME "file.tone"` (V32SYNTH: `NAME.song`).
  `--rom-xml` writes packrom's ROM definition and `Make.sh` and `Make.bat`, which never replace
  a script v32cs did not write (`--no-build-scripts`).
- `long` is 64-bit: v32cs passes `--long-long=64` to v32cc when the program uses it.
- Samples: `hello.cs`; `catch.cs`, a small game (classes, a `List`, sprites, sounds and the best
  score on the memory card).
- Project: a Makefile like V32BASIC's (`check`, `test`, `mancheck`, `version`, `install`,
  `sysinstall`, `dist`, `archive`), CMake with ctest and CPack, GitHub workflows (CI and release
  builds), the manual page, and `tests/run.sh` with 20 tests run in v32sim.
