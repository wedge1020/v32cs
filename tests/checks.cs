// array checks, in a call (no -O) and in the code (-O2, -O3): what fails, when, and what it leaves behind
using System;
class P { public int V; }
class T {
    static int[] a = { 1, 2, 3, 4, 5 };
    static int[] nul;
    static int calls;
    static int Idx(int i) { calls++; return i; }
    static int Run(int upto) {
        int sum = 0, i = 0, last = -1;
        try {
            for (i = 0; i < upto; i++) { last = i; sum += a[i] * 10; a[i] += 1; }
            sum += 1000;
        } catch (IndexOutOfRangeException) { sum += i * 100000; }
        finally { sum += last; }
        return sum;
    }
    static int Deep(int[] b, int n) { int s = 0; for (int i = 0; i < n; i++) s += b[b[i] % b.Length] + i; return s; }
    static void Main() {
        Console.WriteLine(Run(5)); Console.WriteLine(Run(9));
        int k = 7, m = 3;
        for (int r = 0; r < 4; r++) {
            try { k += Deep(a, 4 + r); m = m * 2 + r; } catch (Exception e) { Console.WriteLine(e.GetType().Name + " k=" + k + " m=" + m + " r=" + r); }
        }
        try { nul[0] = 1; } catch (NullReferenceException) { Console.WriteLine("null"); }
        try { a[-1] = 1; } catch (IndexOutOfRangeException) { Console.WriteLine("neg"); }
        a[Idx(2)] += 5; a[Idx(1)]++; Console.WriteLine(a[2] + " " + a[1] + " " + calls);
        P[] ps = new P[3]; ps[Idx(1)] = new P(); ps[1].V += 4; ps[1].V++; Console.WriteLine(ps[1].V);
        string[] s = { "x", "y" }; s[a[0] - 3 + 1] += "z"; Console.WriteLine(s[0] + s[1]);
        int[] z = new int[0]; try { Console.WriteLine(z[0]); } catch (Exception e) { Console.WriteLine(e.Message); }
    }
}
