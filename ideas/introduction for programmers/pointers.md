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

See {{<link "Helpful memory management.md">}}.

Next: {{<link "what the compiler knows.md">}}
