// Collections.cs -- List, Dictionary, Queue, Stack and the Array helpers, in plain C#.
// Each is expanded for the types a program uses it with (List<int> and List<string> are
// two separate pieces of code), and only what is used is translated.

namespace System.Collections.Generic
{
    public class KeyNotFoundException : SystemException
    {
        public KeyNotFoundException() : base("The given key was not present in the dictionary.") { }
        public KeyNotFoundException(string message) : base(message) { }
    }

    /// What a method with yield returns: MoveNext() runs it to its next yield return.
    public interface IEnumerator<T>
    {
        T Current { get; }
        bool MoveNext();
    }

    public interface IEnumerable<T>
    {
        IEnumerator<T> GetEnumerator();
    }

    /// The object behind a method with yield; the method's parameters and locals follow it in
    /// memory (see emit_iterator in emit.c, which knows these fields).
    public sealed class Iterator<T> : IEnumerator<T>, IEnumerable<T>
    {
        int _state;                 // 0 not started, n after the nth yield, -1 ended
        int _step;                  // the C function of the body
        int _words;                 // the object's size
        T _current;
        public T Current => _current;
        public bool MoveNext() => Step(this);
        /// A fresh run of the method with the same arguments, so an IEnumerable can be used twice.
        public IEnumerator<T> GetEnumerator() => (Iterator<T>)Copy(this);
        [Native("cs_iter_step")] static extern bool Step(object it);
        [Native("cs_iter_copy")] static extern object Copy(object it);
    }

    public class List<T> : IDisposable
    {
        T[] _items;
        int _size;

        public List() { _items = new T[4]; }
        /// Frees the storage (v32.Delete calls it; the items themselves are not deleted).
        public void Dispose() { v32.Free(_items); _items = null; _size = 0; }
        public List(int capacity) { _items = new T[capacity < 4 ? 4 : capacity]; }

        public int Count => _size;
        public int Capacity => _items.Length;

        public T this[int index]
        {
            get
            {
                if (index < 0 || index >= _size)
                    throw new ArgumentOutOfRangeException("Index was out of range. Must be non-negative and less than the size of the collection.");
                return _items[index];
            }
            set
            {
                if (index < 0 || index >= _size)
                    throw new ArgumentOutOfRangeException("Index was out of range. Must be non-negative and less than the size of the collection.");
                _items[index] = value;
            }
        }

        void Grow(int need)
        {
            int n = _items.Length * 2;
            if (n < need)
                n = need;
            T[] a = new T[n];
            for (int i = 0; i < _size; i++)
                a[i] = _items[i];
            v32.Delete(_items);
            _items = a;
        }

        public void Add(T item)
        {
            if (_size == _items.Length)
                Grow(_size + 1);
            _items[_size] = item;
            _size++;
        }

        public void Insert(int index, T item)
        {
            if (index < 0 || index > _size)
                throw new ArgumentOutOfRangeException("Index must be within the bounds of the List.");
            if (_size == _items.Length)
                Grow(_size + 1);
            for (int i = _size; i > index; i--)
                _items[i] = _items[i - 1];
            _items[index] = item;
            _size++;
        }

        public void RemoveAt(int index)
        {
            if (index < 0 || index >= _size)
                throw new ArgumentOutOfRangeException("Index was out of range. Must be non-negative and less than the size of the collection.");
            for (int i = index; i < _size - 1; i++)
                _items[i] = _items[i + 1];
            _size--;
            _items[_size] = default(T);
        }

        public void RemoveRange(int index, int count)
        {
            for (int k = 0; k < count; k++)
                RemoveAt(index);
        }

        public int IndexOf(T item)
        {
            for (int i = 0; i < _size; i++)
                if (_items[i].Equals(item))
                    return i;
            return -1;
        }

        public bool Contains(T item) => IndexOf(item) >= 0;

        public bool Remove(T item)
        {
            int i = IndexOf(item);
            if (i < 0)
                return false;
            RemoveAt(i);
            return true;
        }

        public int RemoveAll(Predicate<T> match)
        {
            int j = 0, n = _size;
            for (int i = 0; i < _size; i++)
                if (!match(_items[i]))
                    _items[j++] = _items[i];
            for (int i = j; i < _size; i++)
                _items[i] = default(T);
            _size = j;
            return n - j;
        }

        public T Find(Predicate<T> match)
        {
            for (int i = 0; i < _size; i++)
                if (match(_items[i]))
                    return _items[i];
            return default(T);
        }

        public int FindIndex(Predicate<T> match)
        {
            for (int i = 0; i < _size; i++)
                if (match(_items[i]))
                    return i;
            return -1;
        }

        public bool Exists(Predicate<T> match) => FindIndex(match) >= 0;

        public void ForEach(Action<T> action)
        {
            for (int i = 0; i < _size; i++)
                action(_items[i]);
        }

        public void Clear()
        {
            for (int i = 0; i < _size; i++)
                _items[i] = default(T);
            _size = 0;
        }

        public void Reverse()
        {
            for (int i = 0, j = _size - 1; i < j; i++, j--)
            {
                T t = _items[i];
                _items[i] = _items[j];
                _items[j] = t;
            }
        }

        public void Sort(Comparison<T> comparison) => Sorter<T>.Sort(_items, 0, _size, comparison);
        public void Sort() => Sorter<T>.SortNatural(_items, 0, _size);

        public List<T> FindAll(Predicate<T> match)
        {
            var r = new List<T>();
            for (int i = 0; i < _size; i++)
                if (match(_items[i]))
                    r.Add(_items[i]);
            return r;
        }

        public T FindLast(Predicate<T> match)
        {
            for (int i = _size - 1; i >= 0; i--)
                if (match(_items[i]))
                    return _items[i];
            return default(T);
        }

        public int FindLastIndex(Predicate<T> match)
        {
            for (int i = _size - 1; i >= 0; i--)
                if (match(_items[i]))
                    return i;
            return -1;
        }

        public bool TrueForAll(Predicate<T> match)
        {
            for (int i = 0; i < _size; i++)
                if (!match(_items[i]))
                    return false;
            return true;
        }

        public int LastIndexOf(T item)
        {
            for (int i = _size - 1; i >= 0; i--)
                if (_items[i].Equals(item))
                    return i;
            return -1;
        }

        public void AddRange(List<T> items)
        {
            int n = items.Count;
            for (int i = 0; i < n; i++)
                Add(items[i]);
        }

        public void AddRange(T[] items)
        {
            for (int i = 0; i < items.Length; i++)
                Add(items[i]);
        }

        public List<T> GetRange(int index, int count)
        {
            if (index < 0 || count < 0 || index > _size - count)
                throw new ArgumentOutOfRangeException();
            var r = new List<T>(count);
            for (int i = 0; i < count; i++)
                r.Add(_items[index + i]);
            return r;
        }

        public List<TOutput> ConvertAll<TOutput>(Func<T, TOutput> converter)
        {
            var r = new List<TOutput>(_size);
            for (int i = 0; i < _size; i++)
                r.Add(converter(_items[i]));
            return r;
        }

        public T[] ToArray()
        {
            T[] a = new T[_size];
            for (int i = 0; i < _size; i++)
                a[i] = _items[i];
            return a;
        }

        public ListEnumerator<T> GetEnumerator() => new ListEnumerator<T>(this);
    }

    public struct ListEnumerator<T>
    {
        List<T> _list;
        int _index;
        public ListEnumerator(List<T> list) { _list = list; _index = -1; }
        public bool MoveNext()
        {
            _index++;
            return _index < _list.Count;
        }
        public T Current => _list[_index];
    }

    public struct KeyValuePair<TKey, TValue>
    {
        public TKey Key { get; }
        public TValue Value { get; }
        public KeyValuePair(TKey key, TValue value) { Key = key; Value = value; }
    }

    public class Dictionary<TKey, TValue> : IDisposable
    {
        int[] _buckets;         // first entry + 1, 0 = none
        int[] _next;            // next entry + 1
        int[] _hashes;
        TKey[] _keys;
        TValue[] _values;
        int _count;             // entries used (some may be free)
        int _free = -1;
        int _freeCount;
        int _version;

        public Dictionary() { Init(8); }
        /// Frees the storage (v32.Delete calls it; the keys and values are not deleted).
        public void Dispose()
        {
            v32.Free(_buckets); v32.Free(_next); v32.Free(_hashes); v32.Free(_keys); v32.Free(_values);
            _buckets = null; _next = null; _hashes = null; _keys = null; _values = null;
            _count = 0; _freeCount = 0;
        }
        public Dictionary(int capacity) { Init(capacity < 8 ? 8 : capacity); }

        void Init(int n)
        {
            _buckets = new int[n];
            _next = new int[n];
            _hashes = new int[n];
            _keys = new TKey[n];
            _values = new TValue[n];
        }

        public int Count => _count - _freeCount;
        public int Version => _version;

        int Hash(TKey key) => key.GetHashCode() & 0x7FFFFFFF;

        int Find(TKey key)
        {
            int h = Hash(key);
            int i = _buckets[h % _buckets.Length] - 1;
            while (i >= 0)
            {
                if (_hashes[i] == h && _keys[i].Equals(key))
                    return i;
                i = _next[i] - 1;
            }
            return -1;
        }

        void Resize()
        {
            int n = _keys.Length * 2;
            int[] nb = new int[n], nn = new int[n], nh = new int[n];
            TKey[] nk = new TKey[n];
            TValue[] nv = new TValue[n];
            for (int i = 0; i < _count; i++)
            {
                nh[i] = _hashes[i];
                nk[i] = _keys[i];
                nv[i] = _values[i];
                int b = nh[i] % n;
                nn[i] = nb[b];
                nb[b] = i + 1;
            }
            v32.Delete(_buckets);
            v32.Delete(_next);
            v32.Delete(_hashes);
            v32.Delete(_keys);
            v32.Delete(_values);
            _buckets = nb;
            _next = nn;
            _hashes = nh;
            _keys = nk;
            _values = nv;
        }

        void Insert(TKey key, TValue value, bool add)
        {
            int i = Find(key);
            if (i >= 0)
            {
                if (add)
                    throw new ArgumentException("An item with the same key has already been added.");
                _values[i] = value;
                _version++;
                return;
            }
            int h = Hash(key);
            if (_freeCount > 0)
            {
                i = _free;
                _free = _next[i] - 1;
                _freeCount--;
            }
            else
            {
                if (_count == _keys.Length)
                    Resize();
                i = _count;
                _count++;
            }
            int b = h % _buckets.Length;
            _hashes[i] = h;
            _keys[i] = key;
            _values[i] = value;
            _next[i] = _buckets[b];
            _buckets[b] = i + 1;
            _version++;
        }

        public void Add(TKey key, TValue value) => Insert(key, value, true);

        public TValue this[TKey key]
        {
            get
            {
                int i = Find(key);
                if (i < 0)
                    throw new KeyNotFoundException();
                return _values[i];
            }
            set { Insert(key, value, false); }
        }

        public bool ContainsKey(TKey key) => Find(key) >= 0;

        public bool TryGetValue(TKey key, out TValue value)
        {
            int i = Find(key);
            if (i < 0)
            {
                value = default(TValue);
                return false;
            }
            value = _values[i];
            return true;
        }

        public TValue GetValueOrDefault(TKey key, TValue fallback)
        {
            int i = Find(key);
            return i < 0 ? fallback : _values[i];
        }

        public bool Remove(TKey key)
        {
            int h = Hash(key);
            int b = h % _buckets.Length;
            int prev = -1;
            int i = _buckets[b] - 1;
            while (i >= 0)
            {
                if (_hashes[i] == h && _keys[i].Equals(key))
                {
                    if (prev < 0)
                        _buckets[b] = _next[i];
                    else
                        _next[prev] = _next[i];
                    _hashes[i] = -1;
                    _keys[i] = default(TKey);
                    _values[i] = default(TValue);
                    _next[i] = _free + 1;
                    _free = i;
                    _freeCount++;
                    _version++;
                    return true;
                }
                prev = i;
                i = _next[i] - 1;
            }
            return false;
        }

        public void Clear()
        {
            for (int i = 0; i < _buckets.Length; i++)
                _buckets[i] = 0;
            for (int i = 0; i < _count; i++)
            {
                _keys[i] = default(TKey);
                _values[i] = default(TValue);
            }
            _count = 0;
            _free = -1;
            _freeCount = 0;
            _version++;
        }

        // for the enumerators: entry i, or -1 when it is free
        public int EntryCount => _count;
        public bool EntryUsed(int i) => _hashes[i] >= 0;
        public TKey EntryKey(int i) => _keys[i];
        public TValue EntryValue(int i) => _values[i];

        public DictionaryEnumerator<TKey, TValue> GetEnumerator() => new DictionaryEnumerator<TKey, TValue>(this);
        public DictionaryKeys<TKey, TValue> Keys => new DictionaryKeys<TKey, TValue>(this);
        public DictionaryValues<TKey, TValue> Values => new DictionaryValues<TKey, TValue>(this);
    }

    public struct DictionaryEnumerator<TKey, TValue>
    {
        Dictionary<TKey, TValue> _d;
        int _i;
        int _version;
        public DictionaryEnumerator(Dictionary<TKey, TValue> d) { _d = d; _i = -1; _version = d.Version; }
        public bool MoveNext()
        {
            if (_version != _d.Version)
                throw new InvalidOperationException("Collection was modified; enumeration operation may not execute.");
            _i++;
            while (_i < _d.EntryCount && !_d.EntryUsed(_i))
                _i++;
            return _i < _d.EntryCount;
        }
        public KeyValuePair<TKey, TValue> Current => new KeyValuePair<TKey, TValue>(_d.EntryKey(_i), _d.EntryValue(_i));
    }

    public struct DictionaryKeys<TKey, TValue>
    {
        Dictionary<TKey, TValue> _d;
        public DictionaryKeys(Dictionary<TKey, TValue> d) { _d = d; }
        public int Count => _d.Count;
        public DictionaryKeyEnumerator<TKey, TValue> GetEnumerator() => new DictionaryKeyEnumerator<TKey, TValue>(_d);
    }

    public struct DictionaryKeyEnumerator<TKey, TValue>
    {
        DictionaryEnumerator<TKey, TValue> _e;
        public DictionaryKeyEnumerator(Dictionary<TKey, TValue> d) { _e = new DictionaryEnumerator<TKey, TValue>(d); }
        public bool MoveNext() => _e.MoveNext();
        public TKey Current => _e.Current.Key;
    }

    public struct DictionaryValues<TKey, TValue>
    {
        Dictionary<TKey, TValue> _d;
        public DictionaryValues(Dictionary<TKey, TValue> d) { _d = d; }
        public int Count => _d.Count;
        public DictionaryValueEnumerator<TKey, TValue> GetEnumerator() => new DictionaryValueEnumerator<TKey, TValue>(_d);
    }

    public struct DictionaryValueEnumerator<TKey, TValue>
    {
        DictionaryEnumerator<TKey, TValue> _e;
        public DictionaryValueEnumerator(Dictionary<TKey, TValue> d) { _e = new DictionaryEnumerator<TKey, TValue>(d); }
        public bool MoveNext() => _e.MoveNext();
        public TValue Current => _e.Current.Value;
    }

    public class Queue<T> : IDisposable
    {
        T[] _items = new T[8];
        /// Frees the storage (v32.Delete calls it).
        public void Dispose() { v32.Free(_items); _items = null; _size = 0; }
        int _head, _size;
        public int Count => _size;
        public void Enqueue(T item)
        {
            if (_size == _items.Length)
            {
                T[] a = new T[_items.Length * 2];
                for (int i = 0; i < _size; i++)
                    a[i] = _items[(_head + i) % _items.Length];
                v32.Delete(_items);
                _items = a;
                _head = 0;
            }
            _items[(_head + _size) % _items.Length] = item;
            _size++;
        }
        public T Dequeue()
        {
            if (_size == 0)
                throw new InvalidOperationException("Queue empty.");
            T v = _items[_head];
            _items[_head] = default(T);
            _head = (_head + 1) % _items.Length;
            _size--;
            return v;
        }
        public T Peek()
        {
            if (_size == 0)
                throw new InvalidOperationException("Queue empty.");
            return _items[_head];
        }
        public bool TryDequeue(out T result)
        {
            if (_size == 0)
            {
                result = default(T);
                return false;
            }
            result = Dequeue();
            return true;
        }
        public void Clear()
        {
            while (_size > 0)
                Dequeue();
            _head = 0;
        }
        public T ItemAt(int i) => _items[(_head + i) % _items.Length];
        public QueueEnumerator<T> GetEnumerator() => new QueueEnumerator<T>(this);
    }

    public struct QueueEnumerator<T>
    {
        Queue<T> _q;
        int _i;
        public QueueEnumerator(Queue<T> q) { _q = q; _i = -1; }
        public bool MoveNext() => ++_i < _q.Count;
        public T Current => _q.ItemAt(_i);
    }

    public class Stack<T> : IDisposable
    {
        T[] _items = new T[8];
        /// Frees the storage (v32.Delete calls it).
        public void Dispose() { v32.Free(_items); _items = null; _size = 0; }
        int _size;
        public int Count => _size;
        public void Push(T item)
        {
            if (_size == _items.Length)
            {
                T[] a = new T[_items.Length * 2];
                for (int i = 0; i < _size; i++)
                    a[i] = _items[i];
                v32.Delete(_items);
                _items = a;
            }
            _items[_size++] = item;
        }
        public T Pop()
        {
            if (_size == 0)
                throw new InvalidOperationException("Stack empty.");
            _size--;
            T v = _items[_size];
            _items[_size] = default(T);
            return v;
        }
        public T Peek()
        {
            if (_size == 0)
                throw new InvalidOperationException("Stack empty.");
            return _items[_size - 1];
        }
        public bool TryPop(out T result)
        {
            if (_size == 0)
            {
                result = default(T);
                return false;
            }
            result = Pop();
            return true;
        }
        public void Clear()
        {
            while (_size > 0)
                Pop();
        }
        public T ItemAt(int i) => _items[_size - 1 - i];
        public StackEnumerator<T> GetEnumerator() => new StackEnumerator<T>(this);
    }

    public struct StackEnumerator<T>
    {
        Stack<T> _s;
        int _i;
        public StackEnumerator(Stack<T> s) { _s = s; _i = -1; }
        public bool MoveNext() => ++_i < _s.Count;
        public T Current => _s.ItemAt(_i);
    }
}
