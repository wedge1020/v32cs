// #tilemap: a map is read as Map[y, x] and nothing else
#tilemap Map "maps/level.tmx"

class TileMapUseErrors
{
    static void Main()
    {
        Map[0, 0] = 1;
        Map[0, 0]++;
        var m = Map;
        int a = Map[1];
        Map_WIDTH = 3;
    }
}
