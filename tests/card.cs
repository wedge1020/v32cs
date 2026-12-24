// card.cs -- the memory card (run twice on the same card)
#saveid "v32cs card test"
using System;
using Vircon32;

static class Program
{
    static void Main()
    {
        Console.WriteLine("card " + MemoryCard.State());
        if (!MemoryCard.Exists("scores")) {
            Console.WriteLine("first run");
            Console.WriteLine("no file " + (MemoryCard.Load("missing") == null) + " " + MemoryCard.Error());
            int[] hi = { 900, 450, 120 };
            Console.WriteLine("saved " + MemoryCard.Save("scores", hi) + " " + MemoryCard.SaveText("name", "ANN \u20ac"));
            Console.WriteLine("temp " + MemoryCard.SaveText("temp", "x") + " " + MemoryCard.Delete("temp") + " " + MemoryCard.Exists("temp"));
            Console.WriteLine(MemoryCard.Error() + " " + MemoryCard.Save("", hi) + " " + MemoryCard.Error());
            // a word of -1 (32 flags in one) is a word like any other
            bool kept = MemoryCard.Save("flags", new[] { 5, -1, -1, 7, -1 });
            int[] flags = MemoryCard.Load("flags");
            Console.WriteLine("flags " + kept + (flags == null ? " lost" : " " + flags.Length + " " + flags[1] + " " + flags[3]));
            MemoryCard.Delete("flags");
            // a card with no room for one more file of that size, then one with its 16 files
            Console.WriteLine(MemoryCard.Save("big", new int[250000]) + " " + MemoryCard.Save("big2", new int[20000]) + " " + MemoryCard.Error());
            int n = 0;
            while (MemoryCard.Save("file" + n, hi)) n++;
            Console.WriteLine(n + " more, " + MemoryCard.Error());
            for (int i = 0; i < n; i++) MemoryCard.Delete("file" + i);
            MemoryCard.Delete("big");
            return;
        }
        Console.WriteLine("second run, state " + MemoryCard.State());
        int[] back = MemoryCard.Load("scores");
        Console.WriteLine(back.Length + ": " + string.Join(",", back));
        string name = MemoryCard.LoadText("name");
        Console.WriteLine(name.Substring(0, 3) + " " + (int)name[4]);
        Console.WriteLine(MemoryCard.Load("missing") == null);
        Console.WriteLine(MemoryCard.LoadText("scores") == null);
    }
}
