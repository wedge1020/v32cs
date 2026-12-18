// generics.cs -- generic methods: constraints, ref parameters, inference
using System;
static class U {
    public static T Max<T>(T a, T b) where T : IComparable<T> => a.CompareTo(b) > 0 ? a : b;
    public static void Swap<T>(ref T a, ref T b) { T t = a; a = b; b = t; }
    public static T First<T>(T[] a) => a[0];
}
class P {
    static void Main() {
        int x = 1, y = 2;
        U.Swap(ref x, ref y);
        Console.WriteLine($"{x} {y} {U.Max(3, 8)} {U.Max("b", "a")} {U.First(new[] {7, 8})}");
    }
}
