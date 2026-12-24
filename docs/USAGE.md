# Using v32cs

**English** | [Español](USAGE.es.md) | [Français](USAGE.fr.md) <!-- langlinks -->

v32cs turns C# into C for v32cc. This page is about the command and the workflow: building a
cartridge, a game's frame loop, managing memory, debugging, and calling C. The language itself is
in [SUBSET.md](SUBSET.md).

## From .cs to cartridge

| step | tool | what |
|---|---|---|
| 1 | `v32cs` | `.cs` files -> one `.c` (the program, then `#include "csrt.c"`) |
| 2 | `v32cc --hosted -I <runtime dir>` | `.c` -> `.asm` |
| 3 | `v32as` | `.asm` -> `.vbin` |
| 4 | `png2vircon`, `wav2vircon`, `packrom` | textures, sounds and the `.v32` cartridge |

`-o game.asm` or `-o game.vbin` runs steps 2 and 3 for you, with v32cc and v32as from `--cc` and
`--as`, `$V32CC` and `$V32AS`, the folder v32cs is in, or `PATH`. v32cs adds what v32cc needs:
`--hosted`, the run-time folder, and `--long-long=64` when the program uses `long`.

```sh
v32cs hello.cs                          # hello.c, to read or to build by hand:
v32cc --hosted -I "$(v32cs --print-runtime-dir)" hello.c -o hello.asm
v32as hello.asm -o hello.vbin

v32cs hello.cs -o hello.vbin            # the same in one step
```

`-O1`, `-O2`, `-O3` or `-Os` (`-O` is `-O2`) sends the assembly through v32opt on the way, found
like the others (`--opt`, `$V32OPT`). Build scripts make an optimized twin of the cartridge
themselves, so these options are not passed on to them.

`-O3` is the one to use for a game: *Embers of Qasira* needs 22% fewer cycles with it in its last
battle (12% with `-O2`), and its program is no larger. `-O2` and `-O3` also check an array index in the code itself
instead of calling the run time; `-O1` and `-Os` keep the call, which is smaller. Nothing has to
be written in the C# source for any of this: the hints v32opt reads come from v32cc and from the
run time.

For a game with pictures and sounds, let v32cs write the ROM definition and the build scripts:

```sh
v32cs catch.cs -o obj/catch.vbin --rom-xml=obj/catch.xml
./Make.sh                               # Windows: Make.bat; the cartridge is bin/catch.v32
```

`Make.sh` and `Make.bat` run v32cs again (with the options you gave), convert every `#texture`
and `#sound` file, and run packrom. Edit the `.cs` files, not the scripts: v32cs rewrites them on
each `--rom-xml` run, and never replaces a script it did not write. `--no-build-scripts` writes
none.

Several files make one program: `v32cs main.cs player.cs level.cs -o game.vbin`. Errors name
the file and line.

## A game's frame loop

Vircon32 runs at 60 frames a second. A game reads the gamepad, updates, draws, and waits for the
next frame with `Time.EndFrame()`:

```csharp
#texture Sheet "gfx/sheet.png"
using Vircon32;

static class Game
{
    static void Main()
    {
        Video.SelectTexture(Sheet);
        Video.DefineRegion(0, 0, 31, 31, 16, 16);      // region 0: a 32x32 sprite, hotspot in the middle
        int x = 320;
        while (!Gamepad.IsPressed(Button.Start))
        {
            if (Gamepad.IsHeld(Button.Left)) x -= 4;
            if (Gamepad.IsHeld(Button.Right)) x += 4;
            Video.ClearScreen(Color.RGB(10, 20, 60));
            Video.DrawRegionAt(x, 180);
            Video.Print(10, 10, $"x = {x}");
            Time.EndFrame();
        }
    }
}
```

`samples/catch.cs` is a complete small game: classes, a `List`, sprites, sounds and a best score
on the memory card.

`Gamepad.IsPressed` is true on the frame a button goes down, `IsHeld` while it is down, and
`IsReleased` on the frame it comes up. `Gamepad.Select(port)` picks the gamepad (0 to 3).

The text console (`Console.WriteLine`) is good for tools, tests and debugging output; it is an
80x24 screen drawn over the frame. `Console.ReadLine` reads a v32kbd keyboard.

## Memory in a game

Pick one of the three `--alloc` modes and write the game for it (SUBSET.md has the details):

- **malloc** (the default): allocate at load time, reuse objects while playing, and free with
  `v32.Delete` what you no longer need. A `List` of enemies that are reused (or replaced and
  deleted, as in `catch.cs`) allocates nothing per frame. v32cs warns about strings built in a
  loop that nothing frees; strings passed straight to `Video.Print` or `Console.Write` are free.
- **arena**: allocate freely during a level, then `v32.ArenaRelease(mark)` at its end.
- **gc**: allocate freely, and call `v32.GCIdle(20000)` where nobody sees a pause (a fade, a
  level change), so that the automatic collection seldom comes. `--gc-threshold` sets how much may
  be allocated before it does.

`v32.HeapUsed()` gives the words in use, to watch for leaks.

## Exceptions

They are off unless you build with `--exceptions`. Without it, a `throw` or a failed run-time
check (an index out of range, null, division by zero, a bad cast) stops the program and prints
the message, which is what you want in a game: the bug shows where it happens. Build with
`--exceptions` for code that catches its own errors, such as parsing.

## Debugging

`-g` puts `#line` markers in the C and passes `-g` on, so v32sim's debugger, its traces and
v32prof all speak in `.cs` lines:

```sh
v32cs game.cs -g -o game.vbin           # then packrom, or Make.sh
v32sim --break=game.cs:42 bin/game.v32  # stops at that line, in the debugger
```

`--keep-c` keeps the C beside the `.vbin`. Each C# method becomes a C function named after its
class and method (`Player_Update`; `Player_Update_s0` in the assembly, and so in v32sim), which helps when reading profiles and traces.

`--null-checks` checks every member access for null (by default v32cs checks only where the
hardware would not catch it), and `--no-bounds-check` drops the array index checks once a game
works.

## Saving on the memory card

`#saveid "my game"` names the game's data, so another game's card is never written. Then:

```csharp
if (MemoryCard.State() == CardState.Ready && MemoryCard.Exists("best"))
    best = MemoryCard.Load("best")[0];
...
MemoryCard.Save("best", new[] { best, games });
MemoryCard.SaveText("name", playerName);
```

`MemoryCard.State()` is `None` with no card, `Blank` for an empty one (saving formats it),
`Ready` for one of this game's, and `Foreign` for another game's (left alone).

`Save` reads the file back, so `true` means that it is on the card. After a `false` (or a `null` from
`Load`), `MemoryCard.Error()` says why:

```csharp
if (!MemoryCard.Save("best", new[] { best, games }))
    message = MemoryCard.Error() == CardError.Full ? "The card is full" : "Could not save";
```

It is `NoCard`, `Foreign`, `BadName`, `Full` (no room, or 16 files already), `NoMemory` (too little RAM),
`NotKept` (what was written is not on the card) or `NoFile`.

## Music and sound effects

`#tone Music "music/game.tone"` reads a V32SYNTH bank (see V32SYNTH.md). Its songs, effects and
instruments are `Music.name`:

```csharp
Synth.Play(Music.theme);                // a `song theme loop` repeats until Synth.StopMusic()
Synth.Sfx(Music.coin);
Synth.Note(1, Music.lead, 60, 30, 12);  // voice 1..12, instrument, MIDI note (60 = middle C), frames, volume 0..15
```

`Synth.VolumeVoice(voice, level)` changes one voice without stopping the song. Level 0 mutes it while its sequencer
keeps running, and per-voice levels persist across song restarts.

v32cs writes the bank's waveforms beside it as `v32synth_<wave>.wav` and adds them to the
cartridge after the program's own `#sound` lines (with `--rom-xml`, the ROM definition and the
build scripts include them).

## Tile maps

```csharp
#tilemap Level "maps/level.tmx"             // the map's first tile layer
#tilemap Walls "maps/level.tmx" "walls"     // the layer called "walls"
...
for (int y = 0; y < Level_HEIGHT; y++)
    for (int x = 0; x < Level_WIDTH; x++)
        if (Level[y, x] != 0)
        {
            Video.SelectRegion(Level[y, x]);
            Video.DrawRegionAt(x * Level_TILE_WIDTH, y * Level_TILE_HEIGHT);
        }
```

`Level[y, x]` is the tile at column `x`, row `y` (both from 0, the top row first): the tile's id
minus the map's first id, so an empty place and tile 0 are both 0, the numbers of the stock
`tiled2vircon`. `Level_WIDTH`, `Level_HEIGHT` (in tiles), `Level_TILE_WIDTH` and
`Level_TILE_HEIGHT` (in pixels) are constants: they can size an array or label a `case`.

The map stays in the cartridge's ROM (v32cc's `#tilemap` puts it there), so it is read only, and
it is not an `int[,]` object: it can be indexed, but not assigned, passed to a method (`DrawTiles`
takes an array: copy the tiles into one) or walked with `foreach`. An index out of range is an
`IndexOutOfRangeException`, as with an array, and is not checked with `--no-bounds-check`.

The file is looked for from the folder of the `.cs` file that names it (a full path works too).
CSV, Base64 (plain, zlib or gzip) and XML layer data are read. A missing file or layer, a damaged
or infinite map and a second hint with the same name are errors; flipped or turned tiles lose
their marks, with a warning (which v32cc repeats).

## Calling C

A `static extern` method with `[Native("name")]` calls the C function of that name:

```csharp
static class Fast
{
    [Native("my_blit")] public static extern void Blit(int[] dst, int x, int y);
}
```

Value types pass as their C types (`int`, `float`, a struct by value), references as
pointers to the objects as `csrt.h` lays them out (an array's elements follow its header,
`cs_string` holds a string's length and characters). The function must be in the C that v32cc
compiles, so this is mostly for the library; `v32.Peek` and `v32.Poke` read and write memory
directly from C#.

## The tests

`make check` builds every test and sample with v32cs, v32cc and v32as, runs each in v32sim and
compares the text screen with `tests/expected/`. It needs those three tools and python3 (found
through `V32CC`, `V32AS`, `V32SIM`, `PATH`, or the sibling folders of a v32tools tree).
`make test` translates only, when the tools are missing. `UPDATE=1 sh tests/run.sh` rewrites the
expected files after a change you have checked by hand.
