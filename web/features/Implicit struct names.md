---
title: "Implicit struct names"
summary: "Use `{}` constructus"
tags:
  - editor
  - xstate
  - for-functions
  - no-identifier
---

### Implicit struct names

```c
sg.setup(&{
    .logger.func = slog_func,
});
```

vs

```c
sg.setup(&(sg.desc){
    .logger.func = slog_func,
});
```

Optionally use namespaces/imports to differentiate/be explicit

```c
sg.setup(&sg.{
    .logger.func = slog_func,
});
```

_todo_: is `sg.` required or is `sg` enough? How does zig and odin handle this?

### Design note

it would be preferable if it was easy to parse so we can provide in-editor hints and special editors like XState

### Proof of concept

In the proof of concept compiler the name can be skipped where it is known what struct is needed:

```c
struct Color { r: int; g: int; b: int; }
struct Desc { title: string; color: Color; }

proc setup(desc: Desc) { print(desc.title); }

func make_default(): Desc { return {title: "cz", color: {r: 0, g: 0, b: 0}}; }

proc main()
{
    setup({title: "hello", color: {r: 255, g: 0, b: 0}});
    var desc: Desc = make_default();
    desc = {...desc, title: "other"};
    setup(desc);
}
```

- It works for arguments, fields, return values, assignments and variables with a type. The struct doesn't have to be imported.
- `let a = {x: 1};` is a error, since nothing says what struct it is. So is a argument for a generic function, if the type arguments have to be found from it.
- The compiler never guesses from the names of the fields. If a union is needed then the variant has to be written, `.Circle{radius: 2}` or `Shape.Circle{radius: 2}`. If a pointer is needed, use `new`.
- Arrays and dictionaries still need their name.
- All fields without a default value need a value, they aren't zero like in the C example. See {{<link "Default values in structs.md">}}. `.logger.func = slog_func` is written as `{logger: {func: slog_func}}`.
- `sg.{` isn't implemented. Modules can't be used as a prefix at all, names are imported instead.

### See also

- {{<link "Functions may return anonymous structs.md">}}
