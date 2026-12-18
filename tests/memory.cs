// memory.cs -- many short-lived objects (run with --alloc=gc and --alloc=arena)
using System;
using System.Collections.Generic;

class Node
{
    public int V;
    public Node Next;
    public string Tag;
}

class Program
{
    static Node keep;
    static void Main()
    {
#if V32CS_ARENA
        int start = v32.ArenaMark();
#endif
        var list = new List<string>();
        for (int round = 0; round < 200; round++)
        {
            // garbage: strings and nodes that nothing keeps
            for (int i = 0; i < 200; i++)
            {
                var n = new Node { V = i, Tag = "tag" + i };
                string s = n.Tag + "/" + round;
                if (i == 7)
                    list.Add(s);
            }
            if (round % 50 == 0)
            {
                var k = new Node { V = round, Next = keep, Tag = $"keep {round}" };
                keep = k;
            }
        }
        int sum = 0;
        for (var n = keep; n != null; n = n.Next)
        {
            Console.WriteLine(n.Tag);
            sum += n.V;
        }
        Console.WriteLine($"{list.Count} {list[0]} {list[199]} {sum}");
#if V32CS_ARENA
        // the arena frees nothing until v32.ArenaRelease: everything made is still there
        Console.WriteLine(v32.HeapUsed() > 200000 ? "arena kept it all" : "arena small " + v32.HeapUsed());
        v32.ArenaRelease(start);
        Console.WriteLine(v32.HeapUsed() < 1000 ? "released" : "not released " + v32.HeapUsed());
#else
        // the collector freed what is no longer reachable
        Console.WriteLine(v32.HeapUsed() < 200000 ? "heap ok" : "heap big " + v32.HeapUsed());
#endif
    }
}
