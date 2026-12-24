// System.cs -- the part of the .NET library v32cs provides, read with every program.
//
// Members marked [Native("name")] are C functions of the run time (csrt.c), or of v32cc's
// own headers; [Borrow] marks the ones that only look at their strings and arrays while
// they run, so the compiler can hand them scratch copies that need no freeing.
// Everything else is ordinary C#, compiled like the program's own code, and only what a
// program uses is translated.

namespace System
{
    public class Object
    {
        [Native("cs_obj_tostring")] public virtual extern string ToString();
        [Native("cs_obj_equals")] public virtual extern bool Equals(object obj);
        [Native("cs_obj_hash")] public virtual extern int GetHashCode();
        [Native("cs_obj_typename")] public extern string GetTypeName();
        [Native("cs_obj_typedesc")] extern int TypeDesc();
        /// The object's type: only its Name and FullName (there is no reflection).
        public Type GetType() => new Type(TypeDesc());
        [Native("cs_obj_refeq")] public static extern bool ReferenceEquals(object a, object b);
        public static bool Equals(object a, object b)
        {
            if (ReferenceEquals(a, b))
                return true;
            if (a == null || b == null)
                return false;
            return a.Equals(b);
        }
    }

    public class ValueType { }

    /// What GetType() gives: a type's name, and == to compare two types. No reflection.
    public struct Type
    {
        int _d;
        public Type(int d) { _d = d; }
        [Native("cs_typedesc_name")] static extern string TypeName(int d, bool full);
        public string Name => TypeName(_d, false);
        public string FullName => TypeName(_d, true);
        public override string ToString() => TypeName(_d, true);
        public static bool operator ==(Type a, Type b) => a._d == b._d;
        public static bool operator !=(Type a, Type b) => a._d != b._d;
        public bool Equals(Type b) => _d == b._d;
        public override int GetHashCode() => _d;
    }
    public class Enum { }
    public class Delegate { }
    public class Array
    {
        public static void Reverse<T>(T[] array) => Reverse(array, 0, array.Length);
        public static void Reverse<T>(T[] array, int index, int length)
        {
            if (index < 0 || length < 0 || index > array.Length - length)
                throw new ArgumentOutOfRangeException();
            for (int i = index, j = index + length - 1; i < j; i++, j--)
            {
                T t = array[i];
                array[i] = array[j];
                array[j] = t;
            }
        }
        public static void Sort<T>(T[] array) => Sorter<T>.SortNatural(array, 0, array.Length);
        public static void Sort<T>(T[] array, Comparison<T> comparison) => Sorter<T>.Sort(array, 0, array.Length, comparison);
        public static int IndexOf<T>(T[] array, T value)
        {
            for (int i = 0; i < array.Length; i++)
                if (array[i].Equals(value))
                    return i;
            return -1;
        }
        public static bool Exists<T>(T[] array, Predicate<T> match)
        {
            for (int i = 0; i < array.Length; i++)
                if (match(array[i]))
                    return true;
            return false;
        }
        public static T Find<T>(T[] array, Predicate<T> match)
        {
            for (int i = 0; i < array.Length; i++)
                if (match(array[i]))
                    return array[i];
            return default(T);
        }
        public static int FindIndex<T>(T[] array, Predicate<T> match)
        {
            for (int i = 0; i < array.Length; i++)
                if (match(array[i]))
                    return i;
            return -1;
        }
        public static TOutput[] ConvertAll<T, TOutput>(T[] array, Func<T, TOutput> converter)
        {
            TOutput[] r = new TOutput[array.Length];
            for (int i = 0; i < array.Length; i++)
                r[i] = converter(array[i]);
            return r;
        }
        public static bool TrueForAll<T>(T[] array, Predicate<T> match)
        {
            for (int i = 0; i < array.Length; i++)
                if (!match(array[i]))
                    return false;
            return true;
        }
        public static T[] FindAll<T>(T[] array, Predicate<T> match)
        {
            int n = 0;
            for (int i = 0; i < array.Length; i++)
                if (match(array[i]))
                    n++;
            T[] r = new T[n];
            n = 0;
            for (int i = 0; i < array.Length; i++)
                if (match(array[i]))
                    r[n++] = array[i];
            return r;
        }
        public static void ForEach<T>(T[] array, Action<T> action)
        {
            for (int i = 0; i < array.Length; i++)
                action(array[i]);
        }
        public static void Fill<T>(T[] array, T value)
        {
            for (int i = 0; i < array.Length; i++)
                array[i] = value;
        }
        public static void Clear<T>(T[] array) => Clear(array, 0, array.Length);
        public static void Clear<T>(T[] array, int index, int length)
        {
            if (index < 0 || length < 0 || index > array.Length - length)
                throw new ArgumentOutOfRangeException();
            for (int i = index; i < index + length; i++)
                array[i] = default(T);
        }
        public static void Copy<T>(T[] source, T[] destination, int length) => Copy(source, 0, destination, 0, length);
        public static void Copy<T>(T[] source, int sourceIndex, T[] destination, int destinationIndex, int length)
        {
            if (length < 0 || sourceIndex < 0 || destinationIndex < 0 || sourceIndex > source.Length - length ||
                destinationIndex > destination.Length - length)
                throw new ArgumentOutOfRangeException();
            if (source == destination && sourceIndex < destinationIndex)
                for (int i = length - 1; i >= 0; i--)
                    destination[destinationIndex + i] = source[sourceIndex + i];
            else
                for (int i = 0; i < length; i++)
                    destination[destinationIndex + i] = source[sourceIndex + i];
        }
        public static void Resize<T>(ref T[] array, int newSize)
        {
            if (newSize < 0)
                throw new ArgumentOutOfRangeException();
            T[] a = new T[newSize];
            if (array != null)
            {
                int n = array.Length < newSize ? array.Length : newSize;
                for (int i = 0; i < n; i++)
                    a[i] = array[i];
                v32.Delete(array);
            }
            array = a;
        }
    }

    /// The sorts of Array.Sort and List<T>.Sort: a merge sort (stable, n log n), with an
    /// insertion sort for short runs.
    public static class Sorter<T>
    {
        public static void Sort(T[] a, int index, int length, Comparison<T> cmp)
        {
            if (index < 0 || length < 0 || index > a.Length - length)
                throw new ArgumentOutOfRangeException();
            int end = index + length;
            const int Run = 12;
            for (int lo = index; lo < end; lo += Run)
            {
                int hi = lo + Run < end ? lo + Run : end;
                for (int i = lo + 1; i < hi; i++)
                {
                    T v = a[i];
                    int j = i - 1;
                    while (j >= lo && cmp(a[j], v) > 0)
                    {
                        a[j + 1] = a[j];
                        j--;
                    }
                    a[j + 1] = v;
                }
            }
            if (length <= Run)
                return;
            T[] tmp = new T[length];
            for (int width = Run; width < length; width *= 2)
            {
                for (int lo = index; lo < end - width; lo += 2 * width)
                {
                    int mid = lo + width, hi = mid + width < end ? mid + width : end;
                    if (cmp(a[mid - 1], a[mid]) <= 0)
                        continue;
                    int i = lo, j = mid, k = 0;
                    while (i < mid && j < hi)
                        tmp[k++] = cmp(a[j], a[i]) < 0 ? a[j++] : a[i++];
                    while (i < mid)
                        tmp[k++] = a[i++];
                    while (j < hi)
                        tmp[k++] = a[j++];
                    for (int m = 0; m < k; m++)
                        a[lo + m] = tmp[m];
                }
            }
            v32.Delete(tmp);
        }

        static int Natural(T x, T y) => x.CompareTo(y);

        public static void SortNatural(T[] a, int index, int length) => Sort(a, index, length, Natural);
    }

    public sealed class String
    {
        public static readonly string Empty = "";
        [Native("cs_str_len")] public extern int Length { get; }
        [Native("cs_str_at")] public extern char this[int index] { get; }
        [Native("cs_str_tostring")] public override extern string ToString();
        [Native("cs_str_equals")] public override extern bool Equals(object obj);
        [Native("cs_str_hash")] public override extern int GetHashCode();
        [Native("cs_str_equals2")] public extern bool Equals(string s);
        [Native("cs_str_isnullorempty")] public static extern bool IsNullOrEmpty(string s);
        [Native("cs_str_isnullorws")] public static extern bool IsNullOrWhiteSpace(string s);
        [Native("cs_str_compare")] public static extern int Compare(string a, string b);
        [Native("cs_str_compareto")] public extern int CompareTo(string s);
        [Native("cs_str_sub1")] public extern string Substring(int start);
        [Native("cs_str_sub2")] public extern string Substring(int start, int length);
        [Native("cs_str_indexofc")] public extern int IndexOf(char c);
        [Native("cs_str_indexofc2")] public extern int IndexOf(char c, int start);
        [Native("cs_str_indexofs")] public extern int IndexOf(string s);
        [Native("cs_str_lastindexofc")] public extern int LastIndexOf(char c);
        [Native("cs_str_containss")] public extern bool Contains(string s);
        [Native("cs_str_containsc")] public extern bool Contains(char c);
        [Native("cs_str_startswith")] public extern bool StartsWith(string s);
        [Native("cs_str_endswith")] public extern bool EndsWith(string s);
        [Native("cs_str_toupper")] public extern string ToUpper();
        [Native("cs_str_tolower")] public extern string ToLower();
        [Native("cs_str_trim")] public extern string Trim();
        [Native("cs_str_trimstart")] public extern string TrimStart();
        [Native("cs_str_trimend")] public extern string TrimEnd();
        [Native("cs_str_padleft")] public extern string PadLeft(int width);
        [Native("cs_str_padleft2")] public extern string PadLeft(int width, char c);
        [Native("cs_str_padright")] public extern string PadRight(int width);
        [Native("cs_str_padright2")] public extern string PadRight(int width, char c);
        [Native("cs_str_replaces")] public extern string Replace(string a, string b);
        [Native("cs_str_replacec")] public extern string Replace(char a, char b);
        [Native("cs_str_insert")] public extern string Insert(int at, string s);
        [Native("cs_str_remove1")] public extern string Remove(int start);
        [Native("cs_str_remove2")] public extern string Remove(int start, int count);
        [Native("cs_str_split")] public extern string[] Split(char c);
        [Native("cs_str_tochararray")] public extern char[] ToCharArray();
        [Native("cs_str_join")] public static extern string Join(string sep, string[] parts);
        /// Each value as its ToString() would give it, with sep between.
        public static string Join<T>(string sep, T[] values)
        {
            var sb = new System.Text.StringBuilder();
            for (int i = 0; i < values.Length; i++) {
                if (i > 0) sb.Append(sep);
                string s = $"{values[i]}";
                sb.Append(s);
                v32.Delete(s);
            }
            string r = sb.ToString();
            v32.Delete(sb);
            return r;
        }
        public static string Join<T>(string sep, System.Collections.Generic.List<T> values)
        {
            var sb = new System.Text.StringBuilder();
            for (int i = 0; i < values.Count; i++) {
                if (i > 0) sb.Append(sep);
                string s = $"{values[i]}";
                sb.Append(s);
                v32.Delete(s);
            }
            string r = sb.ToString();
            v32.Delete(sb);
            return r;
        }
        [Native("cs_str_concat2")] public static extern string Concat(string a, string b);
        [Native("cs_str_concat3")] public static extern string Concat(string a, string b, string c);
        [Native("cs_str_fromchars")] public static extern string FromChars(char[] chars);
        [Native("cs_str_repeat")] public static extern string Repeat(char c, int count);
        // new string(...): v32cs turns these into calls of __New
        [Native("cs_str_fromchars")] public static extern string __New(char[] chars);
        [Native("cs_str_fromchars3")] public static extern string __New(char[] chars, int start, int length);
        [Native("cs_str_repeat")] public static extern string __New(char c, int count);
    }

    public struct Boolean
    {
        public const string TrueString = "True";
        public const string FalseString = "False";
        [Native("cs_bool_tostring")] public extern string ToString();
        [Native("cs_int_equals")] public extern bool Equals(bool b);
        [Native("cs_int_hash")] public extern int GetHashCode();
        [Native("cs_bool_parse")] public static extern bool Parse(string s);
    }

    public struct SByte
    {
        public const sbyte MinValue = -128;
        public const sbyte MaxValue = 127;
        [Native("cs_int_tostring")] public extern string ToString();
        [Native("cs_int_equals")] public extern bool Equals(sbyte b);
        [Native("cs_int_hash")] public extern int GetHashCode();
    }

    public struct Byte
    {
        public const byte MinValue = 0;
        public const byte MaxValue = 255;
        [Native("cs_int_tostring")] public extern string ToString();
        [Native("cs_int_tostringf")] public extern string ToString(string format);
        [Native("cs_int_equals")] public extern bool Equals(byte b);
        [Native("cs_int_hash")] public extern int GetHashCode();
    }

    public struct Int16
    {
        public const short MinValue = -32768;
        public const short MaxValue = 32767;
        [Native("cs_int_tostring")] public extern string ToString();
        [Native("cs_int_equals")] public extern bool Equals(short b);
        [Native("cs_int_hash")] public extern int GetHashCode();
    }

    public struct UInt16
    {
        public const ushort MinValue = 0;
        public const ushort MaxValue = 65535;
        [Native("cs_int_tostring")] public extern string ToString();
        [Native("cs_int_equals")] public extern bool Equals(ushort b);
        [Native("cs_int_hash")] public extern int GetHashCode();
    }

    public struct Int32
    {
        public const int MinValue = -2147483648;
        public const int MaxValue = 2147483647;
        [Native("cs_int_tostring")] public extern string ToString();
        [Native("cs_int_tostringf")] public extern string ToString(string format);
        [Native("cs_int_equals")] public extern bool Equals(int b);
        [Native("cs_int_hash")] public extern int GetHashCode();
        [Native("cs_int_compareto")] public extern int CompareTo(int b);
        [Native("cs_int_parse")] public static extern int Parse(string s);
        [Native("cs_int_tryparse")] public static extern bool TryParse(string s, out int result);
    }

    public struct UInt32
    {
        public const uint MinValue = 0;
        public const uint MaxValue = 4294967295;
        [Native("cs_uint_tostring")] public extern string ToString();
        [Native("cs_uint_tostringf")] public extern string ToString(string format);
        [Native("cs_int_equals")] public extern bool Equals(uint b);
        [Native("cs_int_hash")] public extern int GetHashCode();
    }

    public struct Int64
    {
        [Native("cs_long_tostring")] public extern string ToString();
        [Native("cs_long_tostringf"), Borrow] public extern string ToString(string format);
        [Native("cs_long_compareto")] public extern int CompareTo(long b);
        public const long MaxValue = 9223372036854775807;
        public const long MinValue = -9223372036854775807 - 1;
        [Native("cs_long_equals")] public extern bool Equals(long b);
        [Native("cs_long_hash")] public extern int GetHashCode();
    }

    public struct UInt64
    {
        [Native("cs_ulong_tostring")] public extern string ToString();
        [Native("cs_ulong_tostringf"), Borrow] public extern string ToString(string format);
        [Native("cs_long_equals")] public extern bool Equals(ulong b);
        [Native("cs_long_hash")] public extern int GetHashCode();
    }

    public struct Char
    {
        public const char MinValue = '\0';
        public const char MaxValue = '\xFFFF';
        [Native("cs_char_tostring")] public extern string ToString();
        [Native("cs_int_equals")] public extern bool Equals(char b);
        [Native("cs_int_hash")] public extern int GetHashCode();
        [Native("cs_int_compareto")] public extern int CompareTo(char b);
        [Native("cs_char_isdigit")] public static extern bool IsDigit(char c);
        [Native("cs_char_isletter")] public static extern bool IsLetter(char c);
        [Native("cs_char_isletterordigit")] public static extern bool IsLetterOrDigit(char c);
        [Native("cs_char_iswhitespace")] public static extern bool IsWhiteSpace(char c);
        [Native("cs_char_isupper")] public static extern bool IsUpper(char c);
        [Native("cs_char_islower")] public static extern bool IsLower(char c);
        [Native("cs_char_ispunct")] public static extern bool IsPunctuation(char c);
        [Native("cs_char_toupper")] public static extern char ToUpper(char c);
        [Native("cs_char_tolower")] public static extern char ToLower(char c);
    }

    public struct Single
    {
        public const float MinValue = -3.40282347E+38f;
        public const float MaxValue = 3.40282347E+38f;
        public const float Epsilon = 1.401298E-45f;
        [Native("cs_float_tostring")] public extern string ToString();
        [Native("cs_float_tostringf")] public extern string ToString(string format);
        [Native("cs_float_equals")] public extern bool Equals(float b);
        [Native("cs_int_hash")] public extern int GetHashCode();
        [Native("cs_float_compareto")] public extern int CompareTo(float b);
        [Native("cs_float_parse")] public static extern float Parse(string s);
        [Native("cs_float_tryparse")] public static extern bool TryParse(string s, out float result);
        [Native("cs_float_isnan")] public static extern bool IsNaN(float f);
        [Native("cs_float_isinf")] public static extern bool IsInfinity(float f);
    }

    public struct Double
    {
        public const double MinValue = -3.40282347E+38;
        public const double MaxValue = 3.40282347E+38;
        [Native("cs_float_tostring")] public extern string ToString();
        [Native("cs_float_tostringf")] public extern string ToString(string format);
        [Native("cs_float_equals")] public extern bool Equals(double b);
        [Native("cs_int_hash")] public extern int GetHashCode();
        [Native("cs_float_compareto")] public extern int CompareTo(double b);
        [Native("cs_float_parse")] public static extern double Parse(string s);
        [Native("cs_float_isnan")] public static extern bool IsNaN(double f);
    }

    // ---- exceptions: the run time reads _message and _inner, so they come first ----
    public class Exception
    {
        string _message;
        Exception _inner;
        public Exception() { }
        public Exception(string message) { _message = message; }
        public Exception(string message, Exception innerException) { _message = message; _inner = innerException; }
        [Native("cs_exc_message")] public extern string Message { get; }
        public Exception InnerException => _inner;
        [Native("cs_exc_tostring")] public override extern string ToString();
    }

    public class SystemException : Exception
    {
        public SystemException() { }
        public SystemException(string message) : base(message) { }
    }

    public class InvalidOperationException : SystemException
    {
        public InvalidOperationException() : base("Operation is not valid due to the current state of the object.") { }
        public InvalidOperationException(string message) : base(message) { }
    }

    public class ArgumentException : SystemException
    {
        public ArgumentException() : base("Value does not fall within the expected range.") { }
        public ArgumentException(string message) : base(message) { }
    }

    public class ArgumentNullException : ArgumentException
    {
        public ArgumentNullException() : base("Value cannot be null.") { }
        public ArgumentNullException(string paramName) : base("Value cannot be null. (Parameter '" + paramName + "')") { }
    }

    public class ArgumentOutOfRangeException : ArgumentException
    {
        public ArgumentOutOfRangeException() : base("Specified argument was out of the range of valid values.") { }
        public ArgumentOutOfRangeException(string message) : base(message) { }
    }

    public class IndexOutOfRangeException : SystemException
    {
        public IndexOutOfRangeException() : base("Index was outside the bounds of the array.") { }
        public IndexOutOfRangeException(string message) : base(message) { }
    }

    public class NullReferenceException : SystemException
    {
        public NullReferenceException() : base("Object reference not set to an instance of an object.") { }
        public NullReferenceException(string message) : base(message) { }
    }

    public class InvalidCastException : SystemException
    {
        public InvalidCastException() : base("Specified cast is not valid.") { }
        public InvalidCastException(string message) : base(message) { }
    }

    public class DivideByZeroException : SystemException
    {
        public DivideByZeroException() : base("Attempted to divide by zero.") { }
        public DivideByZeroException(string message) : base(message) { }
    }

    public class OutOfMemoryException : SystemException
    {
        public OutOfMemoryException() : base("Out of memory.") { }
        public OutOfMemoryException(string message) : base(message) { }
    }

    public class NotImplementedException : SystemException
    {
        public NotImplementedException() : base("The method or operation is not implemented.") { }
        public NotImplementedException(string message) : base(message) { }
    }

    public class NotSupportedException : SystemException
    {
        public NotSupportedException() : base("Specified method is not supported.") { }
        public NotSupportedException(string message) : base(message) { }
    }

    public class FormatException : SystemException
    {
        public FormatException() : base("Input string was not in a correct format.") { }
        public FormatException(string message) : base(message) { }
    }

    public class OverflowException : SystemException
    {
        public OverflowException() : base("Arithmetic operation resulted in an overflow.") { }
        public OverflowException(string message) : base(message) { }
    }

    // ---- delegates ----
    public delegate void Action();
    public delegate void Action<T>(T arg);
    public delegate void Action<T1, T2>(T1 arg1, T2 arg2);
    public delegate void Action<T1, T2, T3>(T1 arg1, T2 arg2, T3 arg3);
    public delegate TResult Func<TResult>();
    public delegate TResult Func<T, TResult>(T arg);
    public delegate TResult Func<T1, T2, TResult>(T1 arg1, T2 arg2);
    public delegate TResult Func<T1, T2, T3, TResult>(T1 arg1, T2 arg2, T3 arg3);
    public delegate bool Predicate<T>(T obj);
    public delegate int Comparison<T>(T x, T y);

    public interface IDisposable
    {
        void Dispose();
    }

    public interface IComparable<T>
    {
        int CompareTo(T other);
    }

    public interface IEquatable<T>
    {
        bool Equals(T other);
    }

    // ---- the console: the 80x24 text screen ----
    public enum ConsoleColor
    {
        Black, DarkBlue, DarkGreen, DarkCyan, DarkRed, DarkMagenta, DarkYellow, Gray,
        DarkGray, Blue, Green, Cyan, Red, Magenta, Yellow, White
    }

    public static class Console
    {
        [Native("cs_con_ws"), Borrow] public static extern void Write(string s);
        [Native("cs_con_wo"), Borrow] public static extern void Write(object o);
        [Native("cs_con_wi")] public static extern void Write(int v);
        [Native("cs_con_wu")] public static extern void Write(uint v);
        [Native("cs_con_wl")] public static extern void Write(long v);
        [Native("cs_con_wf")] public static extern void Write(float v);
        [Native("cs_con_wb")] public static extern void Write(bool v);
        [Native("cs_con_wc")] public static extern void Write(char v);
        [Native("cs_con_nl")] public static extern void WriteLine();
        [Native("cs_con_wsl"), Borrow] public static extern void WriteLine(string s);
        [Native("cs_con_wol"), Borrow] public static extern void WriteLine(object o);
        [Native("cs_con_wil")] public static extern void WriteLine(int v);
        [Native("cs_con_wul")] public static extern void WriteLine(uint v);
        [Native("cs_con_wll")] public static extern void WriteLine(long v);
        [Native("cs_con_wfl")] public static extern void WriteLine(float v);
        [Native("cs_con_wbl")] public static extern void WriteLine(bool v);
        [Native("cs_con_wcl")] public static extern void WriteLine(char v);
        [Native("cs_con_readline")] public static extern string ReadLine();
        [Native("cs_con_read")] public static extern int Read();
        [Native("cs_con_readkey")] public static extern char ReadKey();
        [Native("cs_con_keyavailable")] public static extern bool KeyAvailable { get; }
        [Native("cs_con_clear")] public static extern void Clear();
        [Native("cs_con_setcursor")] public static extern void SetCursorPosition(int left, int top);
        [Native("cs_con_left")] public static extern int CursorLeft { get; }
        [Native("cs_con_top")] public static extern int CursorTop { get; }
        public static int WindowWidth => 80;
        public static int WindowHeight => 24;
        [Native("cs_con_getfg", "cs_con_setfg")] public static extern ConsoleColor ForegroundColor { get; set; }
        [Native("cs_con_getbg", "cs_con_setbg")] public static extern ConsoleColor BackgroundColor { get; set; }
        [Native("cs_con_resetcolor")] public static extern void ResetColor();
    }

    public static class Math
    {
        public const float PI = 3.14159265f;
        public const float E = 2.71828183f;
        public static int Abs(int v) => v < 0 ? -v : v;
        public static float Abs(float v) => v < 0 ? -v : v;
        public static long Abs(long v) => v < 0 ? -v : v;
        public static int Min(int a, int b) => a < b ? a : b;
        public static int Max(int a, int b) => a > b ? a : b;
        public static uint Min(uint a, uint b) => a < b ? a : b;
        public static uint Max(uint a, uint b) => a > b ? a : b;
        public static long Min(long a, long b) => a < b ? a : b;
        public static long Max(long a, long b) => a > b ? a : b;
        public static float Min(float a, float b) => a < b ? a : b;
        public static float Max(float a, float b) => a > b ? a : b;
        public static int Clamp(int v, int lo, int hi) => v < lo ? lo : v > hi ? hi : v;
        public static float Clamp(float v, float lo, float hi) => v < lo ? lo : v > hi ? hi : v;
        public static int Sign(int v) => v < 0 ? -1 : v > 0 ? 1 : 0;
        public static int Sign(float v) => v < 0 ? -1 : v > 0 ? 1 : 0;
        [Native("sqrtf")] public static extern float Sqrt(float v);
        [Native("sinf")] public static extern float Sin(float v);
        [Native("cosf")] public static extern float Cos(float v);
        [Native("tanf")] public static extern float Tan(float v);
        [Native("asinf")] public static extern float Asin(float v);
        [Native("acosf")] public static extern float Acos(float v);
        [Native("atanf")] public static extern float Atan(float v);
        [Native("atan2f")] public static extern float Atan2(float y, float x);
        [Native("powf")] public static extern float Pow(float x, float y);
        [Native("expf")] public static extern float Exp(float v);
        [Native("logf")] public static extern float Log(float v);
        [Native("log10f")] public static extern float Log10(float v);
        [Native("floorf")] public static extern float Floor(float v);
        [Native("ceilf")] public static extern float Ceiling(float v);
        [Native("cs_math_round")] public static extern float Round(float v);
        [Native("cs_math_truncate")] public static extern float Truncate(float v);
    }

    public class Random
    {
        uint _state;
        public Random() { _state = (uint)Vircon32.Time.Seed(); if (_state == 0) _state = 2463534242; }
        public Random(int seed) { _state = (uint)seed; if (_state == 0) _state = 2463534242; }
        int Step()
        {
            uint x = _state;
            x ^= x << 13;
            x ^= x >> 17;
            x ^= x << 5;
            _state = x;
            return (int)(x >> 1);
        }
        public int Next() => Step();
        public int Next(int max) => max <= 0 ? 0 : Step() % max;
        public int Next(int min, int max) => max <= min ? min : min + Step() % (max - min);
        public float NextSingle() => (Step() & 0xFFFFFF) / 16777216.0f;
        public double NextDouble() => (Step() & 0xFFFFFF) / 16777216.0f;
    }

    public static class Environment
    {
        [Native("cs_exit")] public static extern void Exit(int code);
        public static string NewLine => "\n";
        [Native("cs_tick_count")] public static extern int TickCount { get; }
    }
}

namespace System.Text
{
    /// A string under construction: a growing array of characters.
    public class StringBuilder : IDisposable
    {
        char[] _buf;
        int _len;

        public StringBuilder() { _buf = new char[16]; }
        /// Frees the buffer (v32.Delete calls it); the builder is empty and unusable after.
        public void Dispose() { v32.Free(_buf); _buf = null; _len = 0; }
        public StringBuilder(int capacity) { _buf = new char[capacity < 16 ? 16 : capacity]; }
        public StringBuilder(string value)
        {
            _buf = new char[value == null ? 16 : value.Length + 16];
            Append(value);
        }

        void Ensure(int n)
        {
            if (n <= _buf.Length)
                return;
            int size = _buf.Length * 2;
            if (size < n)
                size = n;
            char[] b = new char[size];
            for (int i = 0; i < _len; i++)
                b[i] = _buf[i];
            v32.Delete(_buf);
            _buf = b;
        }

        public int Length
        {
            get => _len;
            set
            {
                if (value < 0)
                    throw new ArgumentOutOfRangeException();
                Ensure(value);
                for (int i = _len; i < value; i++)
                    _buf[i] = '\0';
                _len = value;
            }
        }

        public int Capacity => _buf.Length;

        public char this[int index]
        {
            get
            {
                if (index < 0 || index >= _len)
                    throw new IndexOutOfRangeException();
                return _buf[index];
            }
            set
            {
                if (index < 0 || index >= _len)
                    throw new IndexOutOfRangeException();
                _buf[index] = value;
            }
        }

        public StringBuilder Append(string s)
        {
            if (s == null)
                return this;
            int n = s.Length;
            Ensure(_len + n);
            for (int i = 0; i < n; i++)
                _buf[_len + i] = s[i];
            _len += n;
            return this;
        }

        public StringBuilder Append(char c)
        {
            Ensure(_len + 1);
            _buf[_len++] = c;
            return this;
        }

        public StringBuilder Append(char c, int count)
        {
            Ensure(_len + count);
            for (int i = 0; i < count; i++)
                _buf[_len++] = c;
            return this;
        }

        StringBuilder AppendTemp(string s)
        {
            Append(s);
            v32.Delete(s);
            return this;
        }

        public StringBuilder Append(int v) => AppendTemp(v.ToString());
        public StringBuilder Append(uint v) => AppendTemp(v.ToString());
        public StringBuilder Append(long v) => AppendTemp(v.ToString());
        public StringBuilder Append(float v) => AppendTemp(v.ToString());
        public StringBuilder Append(double v) => AppendTemp(v.ToString());
        public StringBuilder Append(bool v) => Append(v ? "True" : "False");
        public StringBuilder Append(object o) => o == null ? this : Append(o.ToString());
        public StringBuilder AppendLine() => Append('\n');
        public StringBuilder AppendLine(string s) => Append(s).Append('\n');

        public StringBuilder Insert(int index, string s)
        {
            if (index < 0 || index > _len)
                throw new ArgumentOutOfRangeException();
            if (s == null)
                return this;
            int n = s.Length;
            Ensure(_len + n);
            for (int i = _len - 1; i >= index; i--)
                _buf[i + n] = _buf[i];
            for (int i = 0; i < n; i++)
                _buf[index + i] = s[i];
            _len += n;
            return this;
        }

        public StringBuilder Remove(int start, int length)
        {
            if (start < 0 || length < 0 || start > _len - length)
                throw new ArgumentOutOfRangeException();
            for (int i = start; i + length < _len; i++)
                _buf[i] = _buf[i + length];
            _len -= length;
            return this;
        }

        public StringBuilder Replace(string a, string b)
        {
            if (string.IsNullOrEmpty(a))
                throw new ArgumentException();
            int n = a.Length, m = b == null ? 0 : b.Length;
            for (int i = 0; i <= _len - n; )
            {
                int k = 0;
                while (k < n && _buf[i + k] == a[k]) k++;
                if (k < n) { i++; continue; }
                Remove(i, n);
                Insert(i, b);
                i += m;
            }
            return this;
        }

        public StringBuilder Replace(char a, char b)
        {
            for (int i = 0; i < _len; i++)
                if (_buf[i] == a)
                    _buf[i] = b;
            return this;
        }

        public StringBuilder Clear()
        {
            _len = 0;
            return this;
        }

        public override string ToString() => new string(_buf, 0, _len);
    }
}

// ---- Vircon32's own: v32.Delete and friends, outside every namespace ----
public static class v32
{
    static object _disposing;
    /// Frees an object, array or string now (--alloc=malloc and --alloc=gc; nothing with
    /// --alloc=arena), calling its Dispose() first when it is IDisposable: a List, Dictionary,
    /// Queue, Stack or StringBuilder frees its storage that way. A Dispose() that deletes its own
    /// object is fine: the object is freed once, when Dispose returns.
    public static void Delete(object o)
    {
        if (o == null || o == _disposing)
            return;
        if (o is System.IDisposable d) {
            object prev = _disposing;
            _disposing = o;
            d.Dispose();
            _disposing = prev;
        }
        Free(o);
    }
    /// Frees just this object, array or string, without Dispose().
    [Native("cs_delete")] public static extern void Free(object o);
    /// Where the arena is now (--alloc=arena), to go back to with ArenaRelease.
    [Native("cs_arena_mark")] public static extern int ArenaMark();
    /// Frees everything allocated since the mark (--alloc=arena).
    [Native("cs_arena_release")] public static extern void ArenaRelease(int mark);
    /// Collects now (--alloc=gc); nothing in the other modes.
    [Native("cs_gc_collect")] public static extern void GCCollect();
    /// Collects (--alloc=gc) when at least this many words were allocated since the last
    /// collection; true if it did. For the moments when a pause does not show: a fade, a menu.
    [Native("cs_gc_idle")] public static extern bool GCIdle(int words);
    /// Collections so far.
    [Native("cs_gc_count")] public static extern int GCCount();
    /// Words in use on the heap.
    [Native("cs_heap_used")] public static extern int HeapUsed();
    [Native("cs_peek")] public static extern int Peek(int address);
    [Native("cs_poke")] public static extern void Poke(int address, int value);
    [Native("cs_peekf")] public static extern float PeekFloat(int address);
}
