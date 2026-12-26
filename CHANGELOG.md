# v32cs changes

Newest first. The version string is `V32CS_VERSION` in `inc/v32cs.h` (`v32cs --version`).

## 2026-12-26 (version `20261226-dev`)

- CI: `make check` failed at the translation check, which also read the pages of v32cc, v32as and v32sim under `toolchain/`
  (`tests/checki18n.py`). Behind that, tests failed against v32cc's `main`, which is older than they need: the workflows take
  `main` or `dev` of each tool by its version now (`tests/toolchain_refs.sh`).
- `make clean`, and so `make archive`, removes the project archives of earlier versions: `../v32cs-project-YYYYMMDD.zip`. Archives
  with another name stay.

## 2026-12-24 (version `20261224-dev`)

- An array has `GetLength(d)`, `GetUpperBound(d)` and `GetLowerBound(d)`, so a loop over an `int[,]` can ask for its rows and
  columns, and an enum value has `HasFlag(v)`. All were "has no member named".
- A method, property or lambda that returns a value and has a way to its end without a `return` is an error, as in C#. It
  built, and stopped the program (a lambda: gave some value) when it came to that. A `throw`, `while (true)` and a `switch` with
  `default` count as in C#; a method with a `goto` to a label is still checked at run time only.
- `v32.Delete` and `v32.Free` with `--alloc=malloc` took about 34 cycles for every block on the heap (68000 with 2000 objects); they
  take about 300, whatever is there.
- `Video.Print` leaves the selected region as it was, as `Video.FillRect` does. A sprite drawn without selecting its region again
  showed in the first frame only, the frame loop of docs/USAGE.md too.
- Patterns: a constant against an `object` (`o is 5`, `case Dir.Up:`, `"yes" => ...`) compares type and value; it did not compile, or compared
  the reference. `case int n:`, `case string s when ...:` and `case List<int> l:`, `Type => value` in a switch expression, `x is Dir.Up`, and
  the same variable name in two sections of a `switch` work.
- Text that goes straight to `Video.Print` or `Console.Write` is free in more cases: `x.ToString()` of a number (with a format too) and of an enum
  value, and an interpolated string in a sum (`$"v {v}" + "x"`). They took heap that nothing freed. An enum's `ToString()` no longer boxes it.
- `$"{int.TryParse(s, out int n)} {n}"` ("already declared here"), `Console.WriteLine` of a `byte`, `short`, `ushort` or `sbyte` ("ambiguous"),
  and constants that are infinite (`1f / 0`) work. Overloads are chosen by C#'s better conversion.
- `global::` is read. `string.Join` takes any `List<T>`, and `StringBuilder.Replace` strings.
- A name that is not in the `#tone` file is an error that says so (it was v32cc's, about the C).
- `Make.sh` and `Make.bat` find the pictures and sounds of a source file in a folder below the first one.
- `catch (E e) when (...)`: when the condition is false the next `catch` gets its turn. The exception went on uncaught.
- Static fields whose initializers name another class are set after that class's. They were set in the order of the source, and such a
  field was 0 or null.
- `MemoryCard.SaveText` keeps every character. Those beyond code 255 (the euro sign) lost bits.
- With `-g`, the code that `new` calls belongs to the constructor's lines, not to those of the method after it.
- `samples/catch.cs`: the coin is drawn where it is caught, and does not sound slow after a thud.
- New test: `tests/tutorial.cs`. All of this comes from writing the tutorial series for v32ref.
- `#tilemap NAME "level.tmx" ["Layer"]`: a layer of a Tiled map in the cartridge's ROM, read as `NAME[y, x]`, with
  the constants `NAME_WIDTH`, `NAME_HEIGHT`, `NAME_TILE_WIDTH` and `NAME_TILE_HEIGHT`. The C has v32cc's `#tilemap`
  (v32cc `20261224-dev` or later). The map is read only, and not an `int[,]` object.
- New tests: `tests/tilemap.cs`, `tests/tilemap_errors.cs`, `tests/tilemap_use_errors.cs`.
- `MemoryCard.Error()` says why the last save or load failed (`CardError`: `NoCard`, `Foreign`, `BadName`, `Full`, `NoMemory`,
  `NotKept`, `NoFile`); `Save` gave a bare `false` for all of them.
- `Save` and `SaveText` read the file back and compare it. A card or an emulator that does not keep what is written now
  gives `false` (`NotKept`) instead of a save that is not there. A save that the RAM has no room for is refused before the old one is touched.
- Saves that hold a word of -1 need v32cc `20261224-dev` or later: `fwrite` stopped there before, `Save` gave `false`, and the save
  before it was cut short. `tests/card.cs` checks one.

## 2026-12-23 (version `20261223-dev`)

- `x is Type ? a : b` is a conditional. It was read as the nullable type `Type?` when a name, a string, a number, `(`
  or most keywords came next, and gave a syntax error, or took `a` for a pattern's variable. `as` had the same trouble.
  `Type?` is still a nullable type when no operand follows it.
- A nested class sees the static members, constants, properties and methods of the classes round it, inherited ones
  too, by their bare names. They were looked for in the nested class ("has no member named").
- New test: `tests/nested.cs`.
- `--kbd-port` defaults to 2, the third gamepad, where the other v32 tools and v32emu have the v32kbd keyboard (it was 1). A program that needs the
  old place is built with `--kbd-port=1`.

- The generated build scripts now convert every wavetable WAV written by `#tone` before running packrom, including
  default and aliased wave names, so V32SYNTH games no longer fail with missing `.vsnd` files.
- `Synth.VolumeVoice(voice, level)` exposes V32SYNTH's persistent per-voice gain, allowing individual instrument stems
  to be muted or unmuted without restarting a song. The hardware test checks that a muted voice keeps playing.
- The translation-only test runner now passes `--exceptions` to every test that needs it, and the build-script test sorts
  directory entries in the C locale so it no longer depends on the host's collation.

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
- A member may have the name of its type (`public Trick Trick;`): `Trick.Fire` is the enum's value there too, in
  static code as well. It was "an instance member: a static method has no this".
- The Spanish and French pages are linked from the English ones, installed, and checked by `make check`
  (`tests/checki18n.py`).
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
