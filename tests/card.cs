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
            int[] hi = { 900, 450, 120 };
            Console.WriteLine("saved " + MemoryCard.Save("scores", hi) + " " + MemoryCard.SaveText("name", "ANN \u00e9"));
            Console.WriteLine("temp " + MemoryCard.SaveText("temp", "x") + " " + MemoryCard.Delete("temp") + " " + MemoryCard.Exists("temp"));
            return;
        }
        Console.WriteLine("second run, state " + MemoryCard.State());
        int[] back = MemoryCard.Load("scores");
        Console.WriteLine(back.Length + ": " + string.Join(",", back));
        Console.WriteLine(MemoryCard.LoadText("name"));
        Console.WriteLine(MemoryCard.Load("missing") == null);
        Console.WriteLine(MemoryCard.LoadText("scores") == null);
    }
}
