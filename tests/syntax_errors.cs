// syntax_errors.cs -- C# that is left out of the subset is named, not misread
using System;
using System.Linq;

static class Program
{
    static async void Later() { }
    static System.Collections.Generic.IEnumerable<int> Count() { yield return 1; }
    static void Main()
    {
        unsafe { }
        var q = from x in new[] { 1, 2 } select x;
        var pair = (1, 2);
    }
}
