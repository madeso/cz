---
title: 'Pointers'
summary: '`T&` owns something, `T*` only looks at it'
weight: 50
---

A pointer always points to something on the heap. There are two kinds: `T&` owns what it points to, and `T*` only looks at it.

## Owning pointers

```c
struct Ship { fuel: int; }

func range_of(ship: Ship*): int { return ship.fuel * 10; } // only looks at it
proc refuel(mut ship: Ship&) { ship.fuel += 5; }           // can change it
func scrap(move ship: Ship&) { free(move ship); }          // takes it over

proc owning()
{
    var ship = new(Ship{fuel: 1});
    refuel(mut ship);
    print(string_from_int(range_of(ship)));
    scrap(move ship);
    _ = range_of(ship); // error: ship is moved
}
```

- There is only one owner. A `T&` can't be copied, only given away with `move`. The same goes for everything with a `T&` in it.
- `new` and `free` are regular functions from the `memory` module. If something isn't moved or freed then it is a compile error, and not a leak.
- `.` works directly on a pointer, and `*pointer` is the whole value.

## Null

A pointer is never null, unless there is a `?` after it. Then it has to be checked before it is used:

```c
struct Node { value: int; next: Node&?; }

func sum(node: Node*?): int
{
    if(node == null) return 0;
    return node.value + sum(node.next);
}

func free_all(move first: Node&?)
{
    var node = move first;
    while(node != null)
    {
        let next = move node.next;
        free(move node);
        node = move next;
    }
}

func first_value(node: Node*?): int
{
    if(node != null) return node.value;
    _ = node.value; // error: node could be null
    return 0;
}
```

`free` doesn't free what is inside of the thing that is freed, so forgetting to move `next` is a error. `take(mut node.next)`, also from `memory`, moves the pointer and leaves `null`.

There are operators for when something could be missing:

```c
struct Train { cars: int; pulling: Train*?; proc mut add(count: int) { this.cars += count; } }

func cars(train: Train*?): int
{
    let next = train?.pulling;       // null if there is no train, so this is a Train*?
    _ = train?.cars;                 // error: a int can't be null
    return next?.cars ?? train?.cars ?? 0;
}

proc trains()
{
    var train: Train&? = null;
    train?.add(1);                   // does nothing
    train ??= new(Train{cars: 1, pulling: null});
    train.add(cars(train));          // it can't be null after ??=
    free(move train);
}
```

`a?.b.c()` skips everything after the `?.` if `a` is null, and the right side of `??` is only evaluated if it is needed. They also work with your own structs, if they follow the `Nullish` trait:

```c
from io import print;
from nullish import Nullish;

struct Setting: Nullish
{
    text: string;

    func has_value(): bool { return this.text != ""; }
    func get(): string { return this.text; }
    proc mut set(value: string) { this.text = value; } // only needed for ??=
}

proc settings()
{
    var name = Setting{text: ""};
    print(name ?? "none");
    name ??= "cz";
}
```

See {{<link "Nullish coalescing operators.md">}}.

## Pointers that don't own

A `T&` can be used where a `T*` is needed. A `T*` can be copied and stored, so this is how something points to its parent:

```c
struct Folder
{
    name: string;
    parent: Folder*?;

    func path(): string
    {
        if(this.parent == null) return this.name;
        return this.parent.path() + "/" + this.name;
    }
}

proc folders()
{
    var root = new(Folder{name: "root", parent: null});
    let home = new(Folder{name: "home", parent: root});
    let view: Folder* = home;
    root.name = "C:";
    print(view.path()); // C:/home
    view.name = "";     // error: a * can only be used to look at things
    free(move home);
    free(move root);
}
```

`==` is about if two pointers point to the same thing, and `*a == *b` compares the values:

```c
proc comparing()
{
    let a = new(1);
    let b = new(1);
    let view: int* = a;
    _ = view == a;   // true
    _ = view == b;   // false
    _ = *view == *b; // true
    _ = a == b;      // error: two owners never point to the same thing
    free(move a);
    free(move b);
}
```

Unlike rust, the compiler doesn't check that the owner lives longer. If a `T*` is used after what it points to is freed, then the program stops and prints where it happened. With `--dangling ignore` it isn't checked, and then it is as fast and dangerous as in C++.

## Arrays of pointers

A array or dictionary owns the values in it, so everything in it has to be freed or moved. `move` in a loop empties the array and gives the values to the loop:

```c
from array import Array;
from io import print;
from memory import new, free;

struct Boat { name: string; }

proc boats()
{
    var all = Array [new(Boat{name: "a"}), new(Boat{name: "b"})];
    all.add(new(Boat{name: "c"}));

    for(all each boat) { print(boat.name); } // only looks at them
    let first: Boat* = all[0];
    print(first.name);

    free(move all[1]);  // error: it would still be in the array
    free(all.take(1));  // removes it from the array
    all.clear();        // error: what is in it would be lost
    for(move all each boat)
    {
        free(move boat);
    }
}
```

Without the last loop it is a error, since the boats would be lost. The same goes for a `break` or `return` in it, but `continue` is fine if the boat is freed first. That is also why `all[0] = new(...)` doesn't work, use `replace` that returns the old value.

See {{<link "Helpful memory management.md">}}.

## Interfaces

A `interface` is for when it isn't known what struct something is. Any struct with the functions can be used, also from other modules:

```c
from array import Array;
from io import print;
from memory import new, free;

interface Animal
{
    func legs(): int;
    proc speak();
}

struct Dog
{
    func legs(): int { return 4; }
    proc speak() { print("woof\n"); }
}

struct Bird: Animal // optional, but then a missing function is a error here
{
    can_fly: bool;
    func legs(): int { return 2; }
    proc speak() { print("tweet\n"); }
}

func legs_of(animal: Animal*): int { return animal.legs(); }

proc animals()
{
    let dog = new(Dog{});
    print(f"{legs_of(dog)}\n");

    let all = Array<Animal&> [move dog, new(Bird{can_fly: true})];
    for(all each animal) { animal.speak(); }
    for(move all each animal) { free(move animal); }
    let number: Animal& = new(1); // error: a int has no functions
}

proc values(animal: Animal) { } // error: it can only be used behind a pointer
```

They are pointers as any other: `Animal&` owns the struct and `Animal*` only looks at it. There is no way to find out what struct it is, use a `enum union` for that. A struct that could own something can only be used as a `Animal*`.

See {{<link "Support both open and closed enum structures.md">}}.

Next: {{<link "what the compiler knows.md">}}
