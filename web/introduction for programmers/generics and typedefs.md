---
title: 'Generics and your own types'
summary: '`Pair<A, B>`, `trait Shape {}` and `type Meter = int;`'
weight: 40
---

## Generics

```c
struct Pair<A, B>
{
    first: A;
    second: B;

    func swap(): Pair<B, A> { return Pair<B, A>{first: this.second, second: this.first}; }
}

func pick<T>(a: T, or b: T, when use_a: bool): T { if(use_a) return a; return b; }

proc generics()
{
    let pair = Pair<int, string>{first: 1, second: "a"}.swap();
    print(pick(pair.first, or: "b", when: pair.second == 1));
}
```

The types are always written for structs and unions, and never for functions. Like templates in C++, the code is checked for each type that it is used with. See {{<link "generic types.md">}}.

## Traits

A trait is the functions that a type needs to have:

```c
trait Shape
{
    func area(): int;
    func scaled(times: int): Self;
}

func scaled_area<T: Shape>(shape: T, times: int): int
{
    _ = shape.width; // error: it isn't in the trait
    return shape.scaled(times).area();
}

struct Square
{
    width: int;

    func area(): int { return this.width * this.width; }
    func scaled(times: int): Square { return Square{width: this.width * times}; }
}

struct Circle: Shape // error: there is no scaled
{
    radius: int;
    func area(): int { return this.radius * this.radius * 3; }
}

proc traits()
{
    _ = scaled_area(Square{width: 2}, times: 3);
    _ = scaled_area("a", times: 3); // error
}
```

All structs with the functions have the trait. Writing it after the name of the struct is optional, and then a missing function is a error in the struct instead of where it is used.

Use `<T: Shape + Named>` for more than one, and `trait ArrayLike<T>` if the functions have types that aren't known. See {{<link "traits.md">}}.

## Your own types

`type` makes a new type that can't be mixed up with others, and `alias` is only another name:

```c
type Meter = int;
type Second = int;
alias Name = string;

proc typedefs()
{
    let length: Meter = 100;
    let time: Second = 20;
    let name: Name = "speed";
    print(name + string_from_int(length #as int ./ time #as int));
    _ = length + time; // error: not the same type
}
```

`#as` only changes what the type is called and never the value, except for `#fixed` below. `#as #base` is what the type was declared as. See {{<link "Strong typedefs.md">}}.

A `type` of a number can also have a range, wrap around or have a fixed number of decimals:

```c
type Percent = int #range 0...100; // both 0 and 100 are included
type Hour = int #mod 24;           // 0 to 23
type Price = int #fixed 0.01;      // stored as a int, 1.25 is 125

proc numbers()
{
    var done: Percent = 90;
    done = (done + 30) ./ 2; // only the result has to be in the range
    done += 40; // stops the program if the result is more than 100
    let wrong: Percent = 101; // error

    var hour: Hour = 22;
    hour += 3; // 1

    let price: Price = 19.99;
    let count = 3;
    print(f"{done} {hour} {price * count} {price / 7}\n"); // 100 1 59.97 2.86
}
```

- A value that is known is checked while compiling, and everything else when the program runs.
- Calculations with a `#fixed` are exact, except for `*` and `/` that are rounded to the nearest step. `let ratio: f64 = a / b;` gives a float instead.
- For a `#fixed`, `#as int` removes the decimals: `price #as int` is 19. `19 #as Price` is 19.00.

See {{<link "Types with a range.md">}}.

Both `type` and `alias` can be generic:

```c
type Id<T> = int;
alias Twice<T> = Pair<T, T>;

struct Pair<A, B> { first: A; second: B; }
struct Ship { id: Id<Ship>; }
struct Dock { id: Id<Dock>; }

func find_ship(id: Id<Ship>): Ship { return Ship{id: id}; }

proc generic_typedefs()
{
    let dock = Dock{id: 1};
    _ = find_ship(2);
    _ = find_ship(dock.id); // error: it is a Id<Dock>

    let pair: Pair<int, int> = Twice<int>{first: 1, second: 2};
    print(string_from_int(pair.second));
}
```

Next: {{<link "arrays and dictionaries.md">}}
