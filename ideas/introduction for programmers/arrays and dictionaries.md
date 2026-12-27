---
title: 'Arrays and dictionaries'
summary: '`Array [1, 2, 3]`, `Dictionary {(1: 2)}` and `[]` for your own types'
weight: 45
---

## Arrays

```c
from array import Array;
from io import print;
from convert import string_from_int;

func sum(values: Array<int>): int
{
    var ret = 0;
    for(values each value)
    {
        ret += value;
    }
    return ret;
}

proc main()
{
    var numbers = Array [1, 2, 3];
    numbers[0] = 10;
    numbers.add(4);
    numbers.remove(1); // the index
    print(string_from_int(sum(numbers)) + "\n"); // 17

    let empty: Array<string> = Array [];
    let words = Array ["a", 2]; // error
    let nothing = Array []; // error
    _ = empty;
}
```

The type is found from the values, or from how it is used. If there is nothing to find it from it has to be written: `Array<int> []`.

The functions are `size`, `has`, `get`, `set`, `add`, `take`, `replace`, `remove` and `clear`. `take` removes a value and returns it, and `replace` changes a value and returns the old one.

Arrays are values, just like structs. `let b = a;` is a copy, and a function can't change a array unless it is a `mut` argument.

## Dictionaries

```c
from dictionary import Dictionary;

proc main()
{
    var ages = Dictionary {("Anna": 42), ("Bo": 7)};
    ages["Cecilia"] = 30; // adds the key if it doesn't exist
    ages["Bo"] += 1;
    if(ages.has("Anna"))
    {
        ages.remove("Anna");
    }
    let names = ages.keys(); // a Array<string>, sorted
    _ = names[0];

    var sum = 0;
    for(ages each name, age)
    {
        if(name != "Bo") { sum += age; }
    }
    for(ages each _, age) { sum += age; } // _ if it isn't needed
    for(ages each age) { sum += age; } // error

    let twice = Dictionary {(1: "a"), (1: "b")}; // error
}
```

Only numbers, strings and bools can be keys.

`set`, or `ages["Bo"] = 7`, adds the key if it doesn't exist. With `add` it can't already exist, and with `replace` it has to.

## Looping over values

`for(container each value)` works with everything that is marked with `#array`, and `for(container each key, value)` with everything that is marked with `#dictionary`. A dictionary is sorted by the key.

It also works for your own structs if they have `func size(): int` and `func get(index: int)`, with the names of the arguments that you like:

```c
struct Range
{
    from_value: int;
    to_value: int;

    func size(): int { return this.to_value - this.from_value; }
    func get(index: int): int { return this.from_value + index; }
}

func sum_range(): int
{
    var ret = 0;
    for(Range{from_value: 1, to_value: 4} each value) ret += value;
    return ret; // 6
}
```

If the values aren't known until they are needed, then the struct can have a `next` instead. It returns a `Optional`, or a pointer, and the loop ends when that is empty. The loop uses a copy of the struct:

```c
from optional import Optional;

struct Countdown
{
    left: int;

    proc mut next(): Optional<int>
    {
        if(this.left == 0) { return Optional<int>.none(); }
        this.left -= 1;
        return Optional.of(this.left);
    }
}

func sum_countdown(): int
{
    var ret = 0;
    let countdown = Countdown{left: 4};
    for(countdown each value) ret += value;
    return ret; // 6
}
```

The module `sequence` has functions for these, that only calculate the values that are used:

```c
from io import print;
from array import Array;
from sequence import sequence, count_from, filter, map, first, to_array, reduce;

proc main()
{
    count_from(1) |> filter([](x) => x % 2 == 0) |> first(3) |> reduce(from: 0, [](sum, x) => sum + x) |> print(f"{$}\n"); // 12

    let lengths = Array [1, 2, 3] |> sequence |> map([](x) => x * 2) |> to_array;
    print(f"{lengths[2]}\n"); // 6

    let wrong = Array [1, 2] |> map([](x: int) => x); // error: a array isn't a sequence
}
```

See {{<link "Sequence-oriented programming.md">}}.

The variables can't be changed, and neither can the container inside of the loop. Loop over the index, or a copy, to do that:

```c
from array import Array;

proc main()
{
    var numbers = Array [1, 2, 3];
    for(numbers each number) // error: it is changed in the loop
    {
        numbers.add(number);
    }
}
```

```c
from array import Array;

proc main()
{
    var numbers = Array [1, 2, 3];
    for(var i = 0; i < numbers.size(); i += 1)
    {
        numbers[i] *= 2;
    }
}
```

## When it doesn't exist

Using a index or key that doesn't exist stops the program, and prints where in the code it was. Use `has` first if you don't know:

```
Stopped at a index or key that doesn't exist:
main.cz:8:27: There is nothing at [3] in 'numbers'
```

`numbers[0]` is a copy of the value, so a part of it can't be changed:

```c
from array import Array;

struct Point { x: int; y: int; }

proc main()
{
    var points = Array [Point{x: 1, y: 2}];
    points[0].x = 3; // error
    points[0] = Point{...points[0], x: 3};
}
```

The values can also own something, like in `Array<Ship&>`. See {{<link "pointers.md">}}.

## Your own types

`[]` calls `has` and `get`, or `set` when something is assigned. Any struct with those can use it:

```c
from array import Array;

struct Grid
{
    width: int;
    values: Array<int>;

    func has(index: int): bool { return this.values.has(index); }
    func get(index: int): int { return this.values[index]; }
    proc mut set(index: int, value: int) { this.values[index] = value; }
}

proc main()
{
    var grid = Grid{width: 2, values: Array [1, 2, 3, 4]};
    grid[3] += grid.width;
}
```

`Array` and `Dictionary` aren't known by the compiler. They are declared in the standard library as `struct #array` and `struct #dictionary`, with the C++ type that they are stored in. You can declare your own to use another C++ type:

```c
[cpp(type: "std::deque<T>", include: "<deque>")]
struct #array Queue<T>
{
    func has(index: int): bool;
    #attribute [cpp(code: "return index >= 0 && index < static_cast<std::int64_t>(cz_this.size());")]

    func get(index: int): T;
    #attribute [cpp(code: "return cz_this[static_cast<std::size_t>(index)];")]

    proc mut push(value: T);
    #attribute [cpp(pure: true, code: "cz_this.push_back(value);")]
}

proc main()
{
    var queue = Queue [1, 2];
    queue.push(queue[0]);
}
```

See {{<link "built in types.md">}}.

Next: {{<link "pointers.md">}}
