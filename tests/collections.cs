// collections.cs -- List, Dictionary, Queue, Stack (also run with --alloc=gc)
using System;
using System.Collections.Generic;

delegate int BinOp(int a, int b);

class Item
{
    public string Name;
    public int Price;
    public Item(string n, int p) { Name = n; Price = p; }
}

class Program
{
    static int Add(int a, int b) => a + b;
    static int Apply(BinOp op, int a, int b) => op(a, b);

    static void Main()
    {
        var list = new List<int>();
        for (int i = 0; i < 10; i++)
            list.Add(i * i);
        list.RemoveAt(0);
        Console.WriteLine($"count {list.Count}, [3] = {list[3]}, has 49: {list.Contains(49)}");
        int sum = 0;
        foreach (int v in list)
            sum += v;
        Console.WriteLine($"sum {sum}");
        list.Sort((a, b) => b - a);
        Console.Write("sorted:");
        foreach (int v in list)
            Console.Write($" {v}");
        Console.WriteLine();

        var prices = new Dictionary<string, int>();
        prices["apple"] = 3;
        prices["pear"] = 5;
        prices.Add("plum", 7);
        prices["apple"] += 10;
        Console.WriteLine($"apple {prices["apple"]}, has kiwi {prices.ContainsKey("kiwi")}");
        if (prices.TryGetValue("plum", out int plum))
            Console.WriteLine($"plum {plum}");
        foreach (var kv in prices)
            Console.WriteLine($"{kv.Key} = {kv.Value}");
        prices.Remove("pear");
        Console.WriteLine($"after remove: {prices.Count}");

        var items = new List<Item> { new Item("sword", 50), new Item("shield", 30), new Item("potion", 5) };
        Item cheap = items.Find(it => it.Price < 10);
        Console.WriteLine($"cheap: {cheap.Name}");
        int limit = 40;
        var under = items.FindIndex(it => it.Price < limit);
        Console.WriteLine($"first under {limit}: {under}");

        BinOp op = Add;
        Console.WriteLine(Apply(op, 2, 3));
        Func<int, int> sq = x => x * x;
        Action<string> say = s => Console.WriteLine("say " + s);
        say(sq(9).ToString());
        Predicate<int> even = n => n % 2 == 0;
        Console.WriteLine($"{even(4)} {even(5)}");

        var q = new Queue<string>();
        q.Enqueue("a"); q.Enqueue("b"); q.Enqueue("c");
        Console.WriteLine(q.Dequeue() + q.Peek() + q.Count);
        var st = new Stack<int>();
        st.Push(1); st.Push(2);
        Console.WriteLine(st.Pop() * 10 + st.Peek());

        var keys = new Dictionary<int, string>();
        for (int i = 0; i < 100; i++)
            keys[i * 7] = "v" + i;
        Console.WriteLine(keys[693] + " " + keys.Count);
    }
}
