# C# for Vircon32

**English** | [Español](SUBSET.es.md) | [Français](SUBSET.fr.md) <!-- langlinks -->

This is the C# that v32cs accepts: what works, what works differently on Vircon32, and what is
left out. v32cs translates it to C for v32cc (`--hosted`), so the rules come from two places:
the C# language, and a console where every value is one 32-bit word and there are 4 million
words of memory and no operating system.

The short version: write C# the way you would for a small game in Unity or MonoGame, without
LINQ, `async`, reflection or nullable value types, and decide how objects are freed (the
`--alloc` option). Exceptions are off unless you ask for them (`--exceptions`).

## Programs

A program is one or more `.cs` files with a `static void Main()` (or `static int Main()`) in a
class. Top-level statements are not supported. `using System;`, `using
System.Collections.Generic;`, `using System.Text;` and `using Vircon32;` bring the library in;
namespaces, nested namespaces and `using static` work as in C#.

When `Main` returns, the console prints "Press any key to continue" if the program used the
text screen, and waits.

## Types

| C# | on Vircon32 | notes |
|---|---|---|
| `int`, `uint` | 32 bits | as in C# |
| `short`, `ushort`, `byte`, `sbyte`, `char` | one word each | values wrap to their range as in C# (`(byte)300` is 44) |
| `bool` | one word | `true` is 1 |
| `long`, `ulong` | 64 bits (two words) | v32cs passes `--long-long=64` to v32cc when the program uses them; slower than `int` |
| `float` | 32 bits | as in C# |
| `double` | 32 bits | **the same as `float`**: Vircon32 has no 64-bit floats |
| `decimal` | | not supported |
| `string` | a reference | immutable, UTF-16 code units in one word each |
| `object` | a reference | value types are boxed when stored in one |
| `T[]`, `T[,]` | a reference | bounds-checked (`--no-bounds-check` turns the checks off); `Length`, `Rank`, `GetLength(d)`, `GetUpperBound(d)`; no `[,,]` |

Integer division by zero throws `DivideByZeroException` (the hardware would halt): v32cs emits
the check. `checked` and `unchecked` blocks are accepted, and arithmetic always wraps.

`float` and `double` print the way .NET prints them: the shortest text that reads back as the
same value (`0.33333334`, `3.4028235E+38`).

## What works

- **Classes** with single inheritance, constructors (`: base(...)`, `: this(...)`), `virtual`,
  `override`, `abstract`, `sealed`, `new`, static members and static constructors, `const` and
  `readonly` fields, nested types, object initializers (`new Button { Label = "Go" }`).
- **Interfaces**, generic ones too (`IComparable<T>`); a class implements any number of them.
  Default interface methods are not supported.
- **Structs**, held by value, with constructors, methods, properties and operators; boxed when
  stored in an `object`.
- **Enums**, with explicit values and a base type; `ToString()` gives the name (a combination of flags gives
  its number), and `HasFlag` tests for one.
- **Properties**: auto-properties (`{ get; set; }`, `{ get; private set; }`, initializers),
  expression-bodied ones and full accessors; **indexers** (`this[int x, int y]`).
- **Operators**: overloaded arithmetic, comparison and conversion operators (`implicit`,
  `explicit`) on classes and structs.
- **Generics**: generic classes, structs, interfaces and methods, with constraints (`where T :
  class`, `struct`, `new()`, an interface or a base class). Each instantiation becomes its own C
  code, as in C++ templates. Type arguments of generic methods are inferred, through lambdas too.
- **Methods**: `ref` and `out` parameters (`out var x`), `params` arrays, optional parameters
  and named arguments, overloading, expression bodies; `out _` for a value you do not want. An `init` accessor works as `set`.
- **Statements**: `if`, `while`, `do`, `for`, `foreach` (arrays, strings, `List`, `Dictionary`,
  `Queue`, `Stack`, a method with `yield`, and any type with a `GetEnumerator()` of the usual shape), `switch` on
  integers, enums, chars and strings (with `goto case`, `goto default` and patterns), `break`,
  `continue`, `goto`, `return`, `using`, `lock`-free code only.
- **Expressions**: `is` and `as`, casts, `?:`, `??` and `??=`, `?.`, `nameof`, `typeof(T).Name`,
  `sizeof` (in words), `default`, string interpolation with alignment and formats
  (`$"{score,5}"`, `$"{v:X4}"`, `$"{f:F2}"`, `$"{n:N0}"`, `$"{p:P0}"`), `string.Format` and
  `Console.WriteLine("{0} {1}", a, b)` when the format is a constant.
- **Patterns**: type patterns (`o is Player p`), constants, `null`, `not`, `and`, `or`,
  relational patterns (`k is > 0 and < 5`), `var`, discards, `when` guards, in `is`, in `switch`
  statements and in **switch expressions** (`d switch { Dir.North => "up", _ => "side" }`).
- **Delegates**: declared delegate types, `Action<...>`, `Func<...>`, `Predicate<T>`,
  `Comparison<T>`; method groups (static and instance), **lambdas** with captured locals and
  parameters, and `event` fields with `+=`, `-=` and `?.Invoke(...)` (a delegate holds any
  number of handlers).
- **Iterators**: a method that returns `IEnumerator<T>` or `IEnumerable<T>` may use `yield
  return` and `yield break`, in any loop or `switch`, and is run by `foreach` or step by step with
  `MoveNext()` and `Current`. See "Iterators" below.
- **Exceptions** with `--exceptions`: `try`, `catch` (by type, with `when`), `finally`, `throw`
  and `throw;`, your own exception classes. Without it, see "Exceptions" below.
- **`using`** statements and declarations call `Dispose()` on the way out, in both exception
  modes.
- **Preprocessor**: `#if`, `#elif`, `#else`, `#endif`, `#define`, `#undef`, `#region`,
  `#error`, `#warning`. `V32CS` and `VIRCON32` are always defined, and `V32CS_MALLOC`,
  `V32CS_ARENA` or `V32CS_GC`, and `V32CS_EXCEPTIONS`, by the options.

## The library

`System`: `Object` (`ToString`, `Equals`, `GetHashCode`, `GetType().Name`), `String` (`Length`,
indexing, `Substring`, `IndexOf`, `LastIndexOf`, `Contains`, `StartsWith`, `EndsWith`,
`Replace`, `Split`, `Trim`, `TrimStart`, `TrimEnd`, `PadLeft`, `PadRight`, `ToUpper`, `ToLower`,
`Insert`, `Remove`, `ToCharArray`, `Concat`, `Join`, `Compare`, `IsNullOrEmpty`,
`IsNullOrWhiteSpace`, `new string(char, n)`, `new string(char[])`), the number types' `Parse`,
`TryParse`, `ToString(format)`, `MinValue` and `MaxValue`, `Char.IsDigit` and its friends,
`Math`, `Random`, `Array` (`Sort`, `Reverse`, `IndexOf`, `Fill`, `Resize`, `Copy`, `Find`,
`FindAll`, `Exists`, `ConvertAll`, ...), `Console` (`Write`, `WriteLine`, `ReadLine`, `Read`,
`Clear`, `SetCursorPosition`, colors), `Environment.Exit`, the common exceptions.

`System.Collections.Generic`: `List<T>` (`Add`, `AddRange`, `Insert`, `Remove`, `RemoveAt`,
`RemoveAll`, `RemoveRange`, `Clear`, `Contains`, `IndexOf`, `Find`, `FindAll`, `FindIndex`,
`FindLast`, `Exists`, `TrueForAll`, `ForEach`, `ConvertAll`, `Sort`, `Reverse`, `GetRange`,
`ToArray`, collection initializers), `Dictionary<TKey, TValue>` (indexer, `Add`, `Remove`,
`ContainsKey`, `TryGetValue`, `GetValueOrDefault`, `Keys`, `Values`, `foreach` over
`KeyValuePair`, `["key"] = value` initializers), `Queue<T>`, `Stack<T>`.

`System.Text`: `StringBuilder` (`Append`, `AppendLine`, `Insert`, `Remove`, `Replace`, `Clear`,
the indexer, `Length`).

`Vircon32`: the console itself.

| class | what |
|---|---|
| `Video` | `ClearScreen`, `SelectTexture`, `SelectRegion`, `DefineRegion...`, `DrawRegionAt` (and zoomed, rotated), `SetDrawingScale`, `SetDrawingAngle`, `SetMultiplyColor`, `SetBlendingMode`, `DefineRegionMatrix`, `DrawTiles(map, columns, cameraX, cameraY, tileW, tileH)` (a whole tile layer, fast), `Print(x, y, text)` with the BIOS font, `FillRect` |
| `Color` | `RGB`, `RGBA`, `GrayLevel` and named colors (ints in the console's 0xAABBGGRR form) |
| `Gamepad` | `Select(port)`, `IsConnected`, `IsHeld`, `IsPressed`, `IsReleased` (by `Button`), and the raw `Left()`, `ButtonA()`, ... counters |
| `Audio` | `PlaySound` (returns the channel), `PlaySoundInChannel`, `SelectChannel`, `SetChannelVolume`, `SetChannelSpeed`, `SetSoundLoop`, `StopChannel`, `IsPlaying`, `StopAll` |
| `Time` | `EndFrame` (wait for the next frame: the heart of a game loop), `Wait(frames)`, `FrameCounter`, `Seed` |
| `Synth` | V32SYNTH music and effects from a `#tone` file: `Play`, `Sfx`, `Stop`, `IsPlaying`, `Note`, `Volume`, `VolumeMusic`, `VolumeSfx`, `VolumeVoice` |
| `MemoryCard` | `State()` (`None`, `Ready`, `Blank`, `Foreign`), `Save(name, int[])`, `Load(name)`, `SaveText`, `LoadText`, `Exists`, `Delete`, `FreeWords`, `Error()` (`None`, `NoCard`, `Foreign`, `BadName`, `Full`, `NoMemory`, `NotKept`, `NoFile`) |

And `v32`, in the global namespace: `v32.Delete(obj)`, `v32.Free(obj)`, `v32.ArenaMark()`,
`v32.ArenaRelease(mark)`, `v32.GCCollect()`, `v32.GCIdle(words)`, `v32.GCCount()`, `v32.HeapUsed()`, `v32.Peek(address)`,
`v32.Poke(address, value)`.

Methods marked `[Native("c_name")] extern` call a C function of that name: that is how the
library reaches v32cc's headers, and your program can do the same.

## Cartridge lines

Lines at the top of a file, like those of v32cc, V32BASIC and the other v32 tools:

```csharp
#title "My game"
#version "1.0"
#saveid "my game"                  // names this game's data on the memory card (20 characters count)
#texture Sheet "gfx/sheet.png"     // Sheet is an int: the texture's number
#sound Coin "sfx/coin.wav"         // Coin is an int: the sound's number
#tone Music "music/game.tone"      // Music.theme, Music.jump, ...: the songs, effects and instruments
#tilemap Level "maps/level.tmx"    // Level[y, x]: a layer of a Tiled map, in ROM
```

Textures and sounds are numbered in the order of these lines. `#tone` reads a V32SYNTH bank
(see V32SYNTH.md), writes its waveforms beside it as `v32synth_<wave>.wav` and adds them as
sounds after the program's own; a bank's names are used as `Bank.name` (`Synth.Play(Music.theme)`).
With `--rom-xml`, packrom's ROM definition lists all of them, and `Make.sh` and `Make.bat`
rebuild the whole cartridge.

A `#tilemap` is a layer of a map drawn in Tiled: see [USAGE.md](USAGE.md#tile-maps).

## Memory

Nothing is collected unless you ask for it, as in v32c++. `--alloc` picks the strategy:

- `--alloc=malloc` (the default): objects, arrays and strings come from the C library's malloc
  and live until `v32.Delete(obj)`. `v32.Delete` calls `Dispose()` first when the object is
  `IDisposable`, so deleting a `List`, `Dictionary`, `Queue`, `Stack` or `StringBuilder` frees
  its storage too (but not the objects in it). `v32.Free(obj)` frees one object without
  `Dispose()`. Strings that are passed straight to `Console.Write` or `Video.Print` live in
  scratch space and need no freeing; v32cs warns about a string made in a loop that nothing
  frees (`-Wno-alloc` silences that).
- `--alloc=arena`: everything comes from one block. `v32.ArenaMark()` notes where the arena is,
  and `v32.ArenaRelease(mark)` frees everything allocated since, at once: a level, a frame, a
  menu. `v32.Delete` does nothing.
- `--alloc=gc`: a mark-and-sweep collector frees objects nothing refers to. It runs when
  `--gc-threshold` words have been allocated (a quarter of the heap by default), or on
  `v32.GCCollect()`. A collection reads the live objects that can hold references; strings,
  arrays of numbers and objects without reference fields are kept but never read, so big maps and
  tables cost it next to nothing. Expect 80 to 100 cycles for each live object: 1000 of them take
  under half a frame. `v32.GCIdle(words)` collects only if that many words were allocated
  since the last time: call it where a pause cannot be seen, such as a fade or a level change.

`--heap-words` sizes the arena or the collector's heap (default: all the free memory but
131072 words kept for the C library).

Some C# allocates where it is easy to miss: a lambda that captures locals (its environment), a
delegate `+=` (the list of handlers), boxing a value type, string concatenation and
interpolation, `params` arrays. Under `--alloc=malloc` these live until the program ends unless
you delete them, which is fine for things made once and worth knowing for things made every frame.

## Iterators

```csharp
static IEnumerator<int> Opening(Npc elder)
{
    elder.WalkTo(120, 80);
    yield return 60;                    // the caller waits 60 frames, then calls MoveNext() again
    foreach (string line in speech) { Say(line); yield return 30; }
}
```

The method's parameters and locals live in the iterator's object, so calling it allocates once
and the steps allocate nothing: good for scripts, cutscenes and battle actions. Each
`foreach` over an `IEnumerable<T>` starts the method again with the same arguments. As in C#, `ref`
and `out` parameters are not allowed. Not supported yet: `yield` inside `try` or `using`, in a
struct's method, in a lambda, or in a property; `Dispose()` and `Reset()` on an iterator; and
`List<T>` as an `IEnumerable<T>`.

## Exceptions

Off by default. `throw` then stops the program with the exception's message ("Unhandled
exception. System.IndexOutOfRangeException: Index was outside the bounds of the array."), and
so do the run-time checks (bounds, null, division by zero, invalid casts). `finally` blocks and
`using` still run on the normal ways out of a block (return, break, continue). `try`/`catch` is
an error that names the option.

`--exceptions` makes them work as in C#: a handler stack with setjmp, `catch` by type and with
`when`, `finally` on the way out, `throw;` to rethrow. It costs a little time on every `try`,
`finally` and `using`, and a few words of memory for each one in progress.

## Left out

| C# feature | why, and what to use |
|---|---|
| LINQ (`System.Linq`, query expressions) | not written: loops, iterators, or `List`'s `Find`, `FindAll`, `ConvertAll`, `Sort` |
| `async`, `await`, threads, `lock` | one CPU, no scheduler: do the work a little each frame |
| reflection (`System.Reflection`, `GetType().GetMethods()`, attributes at run time) | only `GetType().Name` and `typeof(T).Name` |
| `dynamic` | no run-time binding |
| nullable value types (`int?`) | not yet: a flag beside the value, or a class |
| tuples (`(1, "a")`) | a struct, or `out` parameters |
| `unsafe`, pointers, `fixed`, `stackalloc` | `v32.Peek` and `v32.Poke`, or `[Native]` C functions |
| records, primary constructors | classes and structs with constructors |
| `new()` without a type, `[1, 2]`, ranges (`a[1..3]`, `a[^1]`), `"""` strings, `null!`, `required` | not yet: write the type, `new[] { 1, 2 }`, `Substring` or `GetRange`, `a[a.Length - 1]` |
| extension methods, property and list patterns (`s is { Length: 2 }`) | a static method called as one, `when` |
| local functions | not yet: a private static method, or a lambda (`Func<...>`) |
| default interface methods | an abstract base class |
| `decimal`, 64-bit `double` | `float`, `long` |
| finalizers | `Dispose()` and `v32.Delete` |
| `string.Format` with a format that is not a constant | interpolation, or `StringBuilder` |

v32cs reports each of these by name rather than misreading it.

## Differences to keep in mind

- `double` is `float`. `1.0 / 3` prints `0.33333334`.
- `sizeof` counts words: `sizeof(int)` and `sizeof(char)` are 1, `sizeof(long)` is 2.
- `char` is one word, so a string of N characters takes about N words.
- `GetHashCode()` of a string is computed from its characters (stable from run to run).
- `Dictionary` enumerates in insertion order while nothing has been removed.
- Arguments are evaluated left to right as written; with named arguments, in the order of the
  method's parameters.
- The text console (`Console.Write`) is an 80x24 screen drawn over the frame; `Video` drawing
  and the console can be mixed, but a game usually draws with `Video.Print`.
- `Console.ReadLine` reads a v32kbd keyboard on gamepad port 2, the third gamepad (`--kbd-port`), with gamepad 0 and
  an on-screen keyboard as fallbacks.
