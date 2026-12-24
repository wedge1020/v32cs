[English](USAGE.md) | [Español](USAGE.es.md) | **Français** <!-- langlinks -->

# Utiliser v32cs

v32cs transforme du C# en C pour v32cc. Cette page traite de la commande et de la façon de travailler :
construire une cartouche, la boucle de trames d'un jeu, la gestion de la mémoire, le débogage et l'appel
de code C. Le langage lui-même est décrit dans [SUBSET.fr.md](SUBSET.fr.md).

## Du .cs à la cartouche

| étape | outil | quoi |
|---|---|---|
| 1 | `v32cs` | fichiers `.cs` -> un seul `.c` (le programme, puis `#include "csrt.c"`) |
| 2 | `v32cc --hosted -I <runtime dir>` | `.c` -> `.asm` |
| 3 | `v32as` | `.asm` -> `.vbin` |
| 4 | `png2vircon`, `wav2vircon`, `packrom` | textures, sons et la cartouche `.v32` |

`-o game.asm` ou `-o game.vbin` exécute les étapes 2 et 3 pour vous, avec v32cc et v32as pris dans
`--cc` et `--as`, dans `$V32CC` et `$V32AS`, dans le dossier où se trouve v32cs, ou dans `PATH`. v32cs
ajoute ce dont v32cc a besoin : `--hosted`, le dossier de l'environnement d'exécution, et
`--long-long=64` quand le programme utilise `long`.

```sh
v32cs hello.cs                          # hello.c, to read or to build by hand:
v32cc --hosted -I "$(v32cs --print-runtime-dir)" hello.c -o hello.asm
v32as hello.asm -o hello.vbin

v32cs hello.cs -o hello.vbin            # the same in one step
```

`-O1`, `-O2`, `-O3` ou `-Os` (`-O` équivaut à `-O2`) fait passer l'assembleur par v32opt en chemin,
trouvé comme les autres (`--opt`, `$V32OPT`). Les scripts de compilation produisent eux-mêmes un jumeau
optimisé de la cartouche, si bien que ces options ne leur sont pas transmises.

`-O3` est l'option à utiliser pour un jeu : *Embers of Qasira* demande 22 % de cycles en moins avec elle dans
son dernier combat (12 % avec `-O2`), et son programme n'est pas plus gros. `-O2` et `-O3` vérifient aussi
l'indice d'un tableau dans le code même au lieu d'appeler la bibliothèque ; `-O1` et `-Os` gardent l'appel,
plus petit. Rien n'est à écrire dans le source C# pour cela : les indications que lit v32opt viennent de
v32cc et de la bibliothèque.

Pour un jeu avec des images et des sons, laissez v32cs écrire la définition de la ROM et les scripts de
compilation :

```sh
v32cs catch.cs -o obj/catch.vbin --rom-xml=obj/catch.xml
./Make.sh                               # Windows: Make.bat; the cartridge is bin/catch.v32
```

`Make.sh` et `Make.bat` relancent v32cs (avec les options que vous avez données), convertissent chaque
fichier de `#texture` et de `#sound`, et lancent packrom. Modifiez les fichiers `.cs`, pas les
scripts : v32cs les réécrit à chaque exécution avec `--rom-xml`, et ne remplace jamais un script qu'il
n'a pas écrit. `--no-build-scripts` n'en écrit aucun.

Plusieurs fichiers forment un seul programme : `v32cs main.cs player.cs level.cs -o game.vbin`. Les
erreurs indiquent le fichier et la ligne.

## La boucle de trames d'un jeu

Vircon32 tourne à 60 trames par seconde. Un jeu lit la manette, met à jour, dessine, et attend la
trame suivante avec `Time.EndFrame()` :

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

`samples/catch.cs` est un petit jeu complet : des classes, une `List`, des sprites, des sons et un
meilleur score sur la carte mémoire.

`Gamepad.IsPressed` est vrai pendant la trame où un bouton s'enfonce, `IsHeld` tant qu'il est enfoncé,
et `IsReleased` pendant la trame où il remonte. `Gamepad.Select(port)` choisit la manette (de 0 à 3).

La console texte (`Console.WriteLine`) convient aux outils, aux tests et aux sorties de débogage ;
c'est un écran de 80x24 dessiné par-dessus la trame. `Console.ReadLine` lit un clavier v32kbd.

## La mémoire dans un jeu

Choisissez l'un des trois modes de `--alloc` et écrivez le jeu en conséquence (SUBSET.fr.md donne les
détails) :

- **malloc** (par défaut) : allouez au chargement, réutilisez les objets pendant la partie et libérez
  avec `v32.Delete` ce dont vous n'avez plus besoin. Une `List` d'ennemis réutilisés (ou remplacés et
  supprimés, comme dans `catch.cs`) n'alloue rien à chaque trame. v32cs avertit des chaînes construites
  dans une boucle que rien ne libère ; les chaînes passées directement à `Video.Print` ou
  `Console.Write` ne coûtent rien.
- **arena** : allouez librement pendant un niveau, puis `v32.ArenaRelease(mark)` à sa fin.
- **gc** : allouez librement, et appelez `v32.GCIdle(20000)` là où personne ne verra de pause (un
  fondu, un changement de niveau), pour que la collecte automatique survienne rarement.
  `--gc-threshold` fixe combien peut être alloué avant qu'elle ne survienne.

`v32.HeapUsed()` donne le nombre de mots utilisés, pour surveiller les fuites.

## Exceptions

Elles sont désactivées à moins de compiler avec `--exceptions`. Sans cette option, un `throw` ou une
vérification à l'exécution qui échoue (un indice hors limites, null, une division par zéro, une
conversion invalide) arrête le programme et affiche le message, ce qui est ce que l'on veut dans un
jeu : le bogue se montre là où il se produit. Compilez avec `--exceptions` le code qui intercepte ses
propres erreurs, comme un analyseur syntaxique.

## Débogage

`-g` place des marqueurs `#line` dans le C et transmet `-g` aux autres outils, si bien que le débogueur
de v32sim, ses traces et v32prof parlent tous en lignes de `.cs` :

```sh
v32cs game.cs -g -o game.vbin           # then packrom, or Make.sh
v32sim --break=game.cs:42 bin/game.v32  # stops at that line, in the debugger
```

`--keep-c` conserve le C à côté du `.vbin`. Chaque méthode C# devient une fonction C nommée d'après sa
classe et sa méthode (`Player_Update` ; `Player_Update_s0` dans l'assembleur, donc dans v32sim), ce qui aide à lire les profils et les traces.

`--null-checks` vérifie null à chaque accès à un membre (par défaut, v32cs ne vérifie que là où le
matériel ne le détecterait pas), et `--no-bounds-check` supprime les vérifications d'indice des
tableaux une fois que le jeu fonctionne.

## Sauvegarder sur la carte mémoire

`#saveid "my game"` donne un nom aux données du jeu, pour que la carte d'un autre jeu ne soit jamais
écrite. Ensuite :

```csharp
if (MemoryCard.State() == CardState.Ready && MemoryCard.Exists("best"))
    best = MemoryCard.Load("best")[0];
...
MemoryCard.Save("best", new[] { best, games });
MemoryCard.SaveText("name", playerName);
```

`MemoryCard.State()` vaut `None` sans carte, `Blank` pour une carte vierge (la sauvegarde la formate),
`Ready` pour une carte de ce jeu et `Foreign` pour celle d'un autre jeu (laissée intacte).

`Save` relit le fichier : `true` signifie donc qu'il est sur la carte. Après un `false` (ou un `null` de
`Load`), `MemoryCard.Error()` dit pourquoi :

```csharp
if (!MemoryCard.Save("best", new[] { best, games }))
    message = MemoryCard.Error() == CardError.Full ? "The card is full" : "Could not save";
```

C'est `NoCard`, `Foreign`, `BadName`, `Full` (plus de place, ou déjà 16 fichiers), `NoMemory` (pas assez
de RAM), `NotKept` (ce qui a été écrit n'est pas sur la carte) ou `NoFile`.

## Musique et effets sonores

`#tone Music "music/game.tone"` lit une banque V32SYNTH (voir V32SYNTH.md). Ses morceaux, effets et
instruments sont `Music.name` :

```csharp
Synth.Play(Music.theme);                // a `song theme loop` repeats until Synth.StopMusic()
Synth.Sfx(Music.coin);
Synth.Note(1, Music.lead, 60, 30, 12);  // voice 1..12, instrument, MIDI note (60 = middle C), frames, volume 0..15
```

`Synth.VolumeVoice(voice, level)` modifie une voix sans arrêter le morceau. Le niveau 0 la rend muette tandis que son
séquenceur continue, et les niveaux par voix sont conservés lors des redémarrages du morceau.

v32cs écrit les formes d'onde de la banque à côté d'elle sous le nom `v32synth_<wave>.wav` et les
ajoute à la cartouche après les lignes `#sound` du programme lui-même (avec `--rom-xml`, la définition
de la ROM et les scripts de compilation les incluent).

## Cartes de tuiles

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

`Level[y, x]` est la tuile de la colonne `x`, ligne `y` (toutes deux à partir de 0, la ligne du
haut d'abord) : le numéro de la tuile moins le premier numéro de la carte, si bien qu'une case vide
et la tuile 0 valent 0, les nombres du `tiled2vircon` officiel. `Level_WIDTH`, `Level_HEIGHT` (en
tuiles), `Level_TILE_WIDTH` et `Level_TILE_HEIGHT` (en pixels) sont des constantes : elles peuvent
dimensionner un tableau ou étiqueter un `case`.

La carte reste dans la ROM de la cartouche (le `#tilemap` de v32cc l'y place) : elle est donc en
lecture seule et n'est pas un objet `int[,]`. On peut l'indexer, mais ni l'affecter, ni la passer à
une méthode (`DrawTiles` reçoit un tableau : copiez-y les tuiles), ni la parcourir avec `foreach`.
Un indice hors limites est une `IndexOutOfRangeException`, comme avec un tableau, et n'est pas
vérifié avec `--no-bounds-check`.

Le fichier est cherché à partir du dossier du fichier `.cs` qui le nomme (un chemin complet
convient aussi). Les données de couche en CSV, Base64 (brut, zlib ou gzip) et XML sont lues. Un
fichier ou une couche absents, une carte abîmée ou infinie et une deuxième directive du même nom
sont des erreurs ; les tuiles retournées ou pivotées perdent leurs marques, avec un avertissement
(que v32cc répète).

## Appeler du C

Une méthode `static extern` dotée de `[Native("name")]` appelle la fonction C de ce nom :

```csharp
static class Fast
{
    [Native("my_blit")] public static extern void Blit(int[] dst, int x, int y);
}
```

Les types valeur sont passés comme leurs types C (`int`, `float`, un struct par valeur), les références
comme des pointeurs vers les objets tels que `csrt.h` les dispose (les éléments d'un tableau suivent son
en-tête, `cs_string` contient la longueur et les caractères d'une chaîne). La fonction doit se trouver
dans le C que compile v32cc, si bien que cela sert surtout à la bibliothèque ; `v32.Peek` et `v32.Poke`
lisent et écrivent la mémoire directement depuis C#.

## Les tests

`make check` construit chaque test et chaque exemple avec v32cs, v32cc et v32as, exécute chacun dans
v32sim et compare l'écran texte avec `tests/expected/`. Il lui faut ces trois outils et python3
(trouvés via `V32CC`, `V32AS`, `V32SIM`, `PATH`, ou les dossiers voisins d'une arborescence v32tools).
`make test` se contente de traduire, quand les outils manquent. `UPDATE=1 sh tests/run.sh` réécrit les
fichiers attendus après une modification que vous avez vérifiée à la main.
