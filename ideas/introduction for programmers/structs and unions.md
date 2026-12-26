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
}
```

All fields need a value, there are no constructors or defaults. Structs are values, so `let a = b;` is a copy.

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
    return {quotient: value / by, rest: value % by};
}

func half(value: int): #auto { return divide(value, by: 2); }

proc anonymous()
{
    let result = half(7);
    print(string_from_int(result.rest));
}
```

`#auto` uses the type of what is returned. Structs, unions and other types can also be declared inside of a function. See {{<link "Functions may return anonymous structs.md">}}.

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
- A case doesn't need a `break`, since it never continues in the next one. In a loop, `break` leaves the loop and not only the `switch`.

See {{<link "Support both open and closed enum structures.md">}}.

Next: {{<link "generics and typedefs.md">}}
