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

`#as` only changes what the type is called and never the value. `#as #base` is what the type was declared as. See {{<link "Strong typedefs.md">}}.

Both can be generic:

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
