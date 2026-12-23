// nested.cs -- a nested class uses the static members of the classes round it; T ? a : b after `is`
using System;
class Animal { public int Legs = 4; }
class Bird : Animal { }
class Box<T> { public T V; }
class Top { protected static int shared = 40; }
class Outer : Top {
    static readonly string[] names = { "a", "b" };
    static int hits;
    static int Size { get; set; }
    const int K = 3;
    static int Twice(int x) => x * 2;
    public static Action Hook;
    public class Inner {
        int at = 1;
        public static int Count() { hits += 2; Size = hits + K; Func<int> f = () => hits + shared; return f(); }
        public string Get() { hits++; Hook?.Invoke(); return names[at] + Twice(at) + Size; }
        public class Deep { public int hits = 100; public int Sum() => hits + K + shared + names.Length; }
    }
    struct S { public int V; public int Up() => V + hits; }
    public static int Try() { S s; s.V = 5; return s.Up(); }
}
class P {
    static string Kind(object o) => o is Bird ? "bird" : o is Animal ? "animal" : "thing";
    static void Main() {
        Outer.Hook = () => Console.WriteLine("hook");
        Console.WriteLine(Outer.Inner.Count());
        Console.WriteLine(new Outer.Inner().Get());
        Console.WriteLine(new Outer.Inner.Deep().Sum());
        Console.WriteLine(Outer.Try());
        Animal a = new Bird();
        int left = 2, right = 4;
        Console.WriteLine($"{Kind(a)} {Kind(new Animal())} {Kind("x")}");
        Console.WriteLine(a is Bird ? left : right);
        Console.WriteLine(a is Bird ? -left : (right));
        Console.WriteLine(a is not Bird ? 1 : a is Bird b ? b.Legs : 0);
        object o = new Box<int> { V = 6 };
        Console.WriteLine(o is Box<int> ? ((Box<int>)o).V : 0);
        Console.WriteLine((a is Bird ? new int[] { 1, 2 } : null).Length);
    }
}
