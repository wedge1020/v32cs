// #tilemap: the layers of a Tiled map in ROM; CSV and Base64+zlib data, a named layer, the sizes
using System;

#tilemap Map "maps/level.tmx"
#tilemap Walls "maps/level.tmx" "walls"     // a named layer
#tilemap Packed "maps/level64.tmx"

class TileMapTest
{
    const int Cells = Map_WIDTH * Map_HEIGHT;
    static int[] seen = new int[Cells];

    static void Main()
    {
        int sum = 0, walls = 0, packed = 0;
        for (int y = 0; y < Map_HEIGHT; y++)
            for (int x = 0; x < Map_WIDTH; x++)
            {
                seen[y * Map_WIDTH + x] = Map[y, x];
                sum += Map[y, x];
                walls += Walls[y, x];
                packed += Packed[y, x];
            }
        Console.WriteLine($"sum {sum} walls {walls} packed {packed}");
        Console.WriteLine($"{Map_WIDTH}x{Map_HEIGHT} tiles of {Map_TILE_WIDTH}x{Map_TILE_HEIGHT}, {seen.Length} cells");
        Console.WriteLine($"corner {Map[2, 4]}, empty {Map[0, 2]}");
        foreach (int i in new[] { -1, 5 })
        {
            try { Console.WriteLine(Map[0, i]); }
            catch (IndexOutOfRangeException) { Console.WriteLine($"column {i} is out of range"); }
            try { Console.WriteLine(Map[i < 0 ? i : 3, 0]); }
            catch (IndexOutOfRangeException) { Console.WriteLine("so is the row"); }
        }
    }
}
