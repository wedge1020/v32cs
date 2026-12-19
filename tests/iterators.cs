// iterators.cs -- methods with yield: every kind of loop around it, locals that live from one
// step to the next, captured ones, generics, recursion; a sequence used twice
using System; using System.Collections.Generic;
class Tree { public int V; public Tree L, R; public Tree(int v){V=v;}
  public void Add(int v){ if (v<V){ if(L==null) L=new Tree(v); else L.Add(v);} else { if(R==null) R=new Tree(v); else R.Add(v);} }
  public IEnumerable<int> Walk(){ if(L!=null) foreach(var x in L.Walk()) yield return x; yield return V; if(R!=null) foreach(var x in R.Walk()) yield return x; } }
struct P { public int X,Y; public P(int x,int y){X=x;Y=y;} }
class Fib : IEnumerable<int> {
  public IEnumerator<int> GetEnumerator() { int a = 0, b = 1; while (true) { yield return a; int t = a + b; a = b; b = t; } } }
static class Program {
  static IEnumerator<string> Keep(int n) { string name = "kept " + n; var l = new List<string>(); for (int i = 0; ; i++) { l.Add(name + i); if (l.Count > 5) l.RemoveAt(0); yield return l[0] + " " + name; } }
  static IEnumerable<int> Count(int a,int b){ for(int i=a;i<=b;i++) yield return i; }
  static IEnumerator<string> Script(string who){
    yield return $"{who} walks";
    var l=new List<int>{3,1,2}; foreach(var i in l) { int k=i*10; yield return $"step {i} {k}"; }
    foreach(char c in "ab") yield return c.ToString();
    string[] a={"x","y"}; foreach(var s in a) yield return s;
    int n=0; while(true){ n++; if(n==2) continue; if(n>4) break; switch(n){ case 1: yield return "one"; break; case 3: yield return "three"; goto case 1; default: yield return "def"; break; } }
    object o = "text"; if (o is string t) { yield return t; yield return t+"!"; }
    Func<int> f = () => n*100; n=7; yield return f().ToString(); n=8; yield return f().ToString();
    P p = new P(1,2); yield return "p"; p.X++; yield return $"{p.X},{p.Y}";
    if (n==8) yield break; yield return "never"; }
  static IEnumerable<T> Twice<T>(IEnumerable<T> src){ foreach(var x in src){ yield return x; yield return x; } }
  static void Main(){
    var t=new Tree(5); foreach(var v in new[]{3,8,1,4,9,7}) t.Add(v);
    foreach(var v in t.Walk()) Console.Write(v+" "); Console.WriteLine();
    var c=Count(1,4); int s=0; foreach(var x in c) s+=x; foreach(var x in c) s+=x; Console.WriteLine(s);
    var e=Script("Ann"); while(e.MoveNext()) Console.Write(e.Current+"; "); Console.WriteLine(e.MoveNext());
    foreach(var x in Twice(Count(1,3))) Console.Write(x); Console.WriteLine();
    // what is only in an iterator's object stays alive
    var a1 = Keep(50); for (int i = 0; i < 400; i++) { a1.MoveNext(); var junk = new int[100]; junk[0] = i; if (i % 100 == 0) v32.GCCollect(); }
    Console.WriteLine(a1.Current);
    var fib = new Fib(); int k = 0; foreach (var v in fib) { Console.Write(v + " "); if (++k == 10) break; } Console.WriteLine();
  }
}
