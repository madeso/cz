---
title: 'Structs and unions'
summary: 'functions in structs, `#extend` and `switch`'
weight: 30
---

```c
struct User
{
    let id: int;    // can't change after the struct is created
    name: string;   // the same as var name: string
}

proc structs()
{
    var user = User{id: 1, name: "Goku"};
    user.name = "Vegeta";
    let copy = User{...user, id: 2}; // all fields from user, except for id
    print(copy.name);
    user.id = 3; // error: id is a let
    user = {id: 4, name: "Piccolo"}; // it is known that this is a User
}
```

The name can be skipped where it is known what struct is needed, like in arguments and return values: `greet({id: 5, name: "Krillin"})`. See {{<link "Implicit struct names.md">}}.

There are no constructors. Structs are values, so `let a = b;` is a copy.

All fields need a value, unless they have a default value:

```c
struct Window
{
    title: string;          // it is a error to not specify it
    id: int = ...;          // the same
    width: int = 800;
    is_open: bool = false;
    seed: int = #undefined; // not initialized, it could be anything
}

proc windows()
{
    let window = Window{title: "cz", id: 1};
    print(f"{window.width} {window.is_open}\n");
    _ = Window{id: 2}; // error: title needs a value
}
```

Default values follow the same rules as a `const`. See {{<link "Default values in structs.md">}}.

## Functions in structs

```c
struct Counter
{
    value: int;

    func twice(): int { return this.value * 2; }
    proc mut add(amount: int) { this.value += amount; } // mut since it changes this
}

proc count()
{
    var counter = Counter{value: 1};
    counter.add(2);
    print(string_from_int(counter.twice()));
}
```

This is only syntax sugar for a function where the first argument is called `this`. Fields always need `this.` before them.

A `static` function has no `this`, and is called on the type. There are no constructors, so this is a common way to create something:

```c
struct Point
{
    x: int;
    y: int;

    static func origin(): Point { return Point{x: 0, y: 0}; }
}

struct Box<T>
{
    value: T;

    static func of(value: T): Box<T> { return Box<T>{value: value}; }
}

proc create()
{
    let point = Point.origin();
    let box = Box.of(point.x); // the same as Box<int>.of(point.x)
    print(string_from_int(box.value));
    _ = point.origin(); // error: origin is static, write Point.origin()
}
```

See {{<link "functions on objects.md">}}.

## Extending a struct

`#extend` puts a struct in another one, and makes it possible to use its fields and functions directly:

```c
struct Animal { name: string; age: int; }
struct Cat #extend Animal { lives: int; }

func age_of(animal: Animal): int { return animal.age; }

proc extend()
{
    let animal = Animal{name: "Puar", age: 5};
    let cat = Cat{...animal, lives: 9};
    print(cat.name);
    _ = age_of(cat.Animal);
    _ = age_of(cat); // error: a Cat isn't a Animal
}
```

It isn't inheritance: there are no virtual functions, and a `Cat` can't be used as a `Animal`. See {{<link "extend keyword.md">}}.

## Structs without a name

A struct that only is used in one place doesn't need a name. This is how to return more than one value:

```c
func divide(value: int, by: int): struct { quotient: int; rest: int; }
{
    return {quotient: value ./ by, rest: value % by};
}

func half(value: int): #auto { return divide(value, by: 2); }

proc anonymous()
{
    let result = half(7);
    print(string_from_int(result.rest));
}
```

`#auto` uses the type of what is returned. Structs, unions and other types can also be declared inside of a function. See {{<link "Functions may return anonymous structs.md">}}.

## Tuples

A few values together, when names wouldn't add anything:

```c
func divide(value: int, by: int): (int, int)
{
    return (value ./ by, value % by);
}

proc tuples()
{
    var both = divide(17, by: 5);
    both.0 += 1;
    print(f"{both.0} {both.1}\n"); // 4 2

    let (quotient, rest) = divide(17, by: 5);
    let (_, only_rest) = divide(9, by: 5); // _ for the ones that aren't needed
    print(f"{quotient} {rest} {only_rest}\n");

    let (a, b, c) = both; // error: there are only two
}
```

See {{<link "tuples.md">}}.

## Unions

A `enum union` is one of its variants, like a enum in rust or a tagged union. A variant is either a struct that already exists or one that is declared in the union:

```c
struct Point { x: int; y: int; }
enum union Shape { Point, Circle { radius: int }, Empty {} }

func size(shape: Shape): int
{
    switch(shape)
    {
        case Point: return shape.x * shape.y;             // shape is a Point here
        case Circle(circle): return circle.radius * 3;    // or give it a name
        case Empty: return 0;
    }
}

proc unions()
{
    let a: Shape = Point{x: 1, y: 2};
    let b: Shape = .Circle{radius: 3};
    print(string_from_int(size(a) + size(b) + size(Shape.Empty{})));

    // without a switch
    if(b == .Circle) { print(string_from_int(b.radius)); }
}
```

- Forgetting a variant in a `switch` is a error.
- If there are several cases before the code, then it isn't known what variant it is and it can't have a name.

See {{<link "Support both open and closed enum structures.md">}}.

## Enums

A `enum` without `union` is a list of names. A `#bitset` is one where the values can be combined:

```c
enum Color { Red, Green = 4, Blue }
enum #bitset Access { Read, Write, Execute, All = Read | Write | Execute }

func is_warm(color: Color): bool
{
    switch(color)
    {
        case Red: return true;
        case Green:
        case Blue: return false;
    }
}

func can_read(access: Access): bool { return access & .Read == .Read; }

proc enums()
{
    let color: Color = .Blue;           // or Color.Blue
    print(string_from_int(color #as int));

    var access = Access.Read | .Write;
    access |= .Execute;
    access &= ~Access.Write;
    if(can_read(access) && is_warm(color)) { print("ok"); }

    let number: int = color;            // error
    let both = Color.Red | Color.Blue;  // error
}
```

- A value that isn't specified is one more than the one before it. In a `#bitset` it is the next free bit.
- The values are `i64`, and `u64` in a `#bitset`. Use `enum Color: u8 { ... }` for another type, but a `#bitset` can only be unsigned.
- A enum isn't a number, so it has to be converted with `#as int`. A number can't be converted to a enum, use a `switch` for that.
- A `#bitset` has `|`, `&`, `^` and `~`. Nothing else has them, not even `int`.

See {{<link "bitset.md">}}.

Next: {{<link "string formatting.md">}}
