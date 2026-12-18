// lambdas.cs -- lambdas with captured locals, generic methods taking delegates, string.Join
using System;
using System.Collections.Generic;

class Counter
{
    int count;
    public Func<int> MakeNext(int step)
    {
        int calls = 0;
        return () => { calls++; count += step; return count * 100 + calls; };
    }
}

class Program
{
    static Func<int, int> Adder(int n) => x => x + n;

    static void Main()
    {
        var actions = new List<Action>();
        for (int i = 0; i < 3; i++)
        {
            int copy = i;
            actions.Add(() => Console.Write($"{copy} "));
        }
        foreach (var a in actions) a();
        Console.WriteLine();

        int total = 0;
        Action<int> add = v => total += v;
        add(5); add(7);
        Console.WriteLine(total);

        var add3 = Adder(3);
        Console.WriteLine(add3(4));

        var c = new Counter();
        var next = c.MakeNext(2);
        next(); next();
        Console.WriteLine(next());

        int outer = 10;
        Func<int, Func<int, int>> curry = a => b => a + b + outer;
        Console.WriteLine(curry(1)(2));

        var words = new List<string> { "pear", "fig", "banana", "kiwi" };
        int minLen = 4;
        var keep = words.FindAll(w => w.Length >= minLen);
        keep.Sort((x, y) => string.Compare(x, y));
        Console.WriteLine(string.Join(",", keep.ToArray()));
        words.ForEach(w => Console.Write(w[0]));
        Console.WriteLine();
        Console.WriteLine(words.Exists(w => w == "fig") + " " + words.TrueForAll(w => w.Length > 2));
        int[] nums = { 5, 3, 9, 1 };
        Array.Sort(nums);
        Console.WriteLine(string.Join(" ", Array.ConvertAll(nums, n => n.ToString())));
    }
}
