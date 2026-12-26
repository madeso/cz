---
title: 'Macros'
summary: 'Like c/c++ but typesafe and work at AST level instead'
tags:
    - for-functions
    - hash-keywords
    - react
---
- Macros have return types and arguments, and just like functions they have types.
- Compile time functions generate values, macros generate "code".
- They operate on the AST, before the types have been resolved.
- They must start with `@`, for example `@foo` and `@bar`. `ex@mple` is invalid.
- They are exported and imported like functions: `from loops import @repeat;`

The design inspiration here is how react function components generate html from it's arguments.

### Two kinds of code

The code in a macro is regular code, but it runs in the compiler. `#emit` is what generates code:

- `#emit { ... }` generates everything in the block
- `#emit(x);` generates a single thing, like the body
- `#(x)` inside of `#emit` inserts something from the macro

```c
#define @repeat(times: int, #body body: Body): Body
{
    for(var i = 0; i < times; i += 1)
    {
        #emit(body);
    }
}
@repeat(4) { print("42"); }

// generates
{ print("42"); }
{ print("42"); }
{ print("42"); }
{ print("42"); }
```

If the loop is in `#emit` then the loop is what is generated, and the number of times doesn't have to be known by the compiler:

```c
#define @repeat(times: Expression<int>, #body body: Body): Body
{
    #emit
    {
        let end = #(times);
        for(var i = 0; i < end; i += 1) { #(body); }
    }
}
```

`#(name)` can also be used where only a name can be, like `let #(name) = 1;` and `#(object).#(field)`. Using `name` without `#()` is a error, since it only exists in the compiler. The other option was to always replace it, but then `ship.name` is ambiguous: is it the field `name`, or the value of `name`?

### Parameters

| Type | What it is | `#(x)` inserts |
|---|---|---|
| `int`, `bool`, `string` | a value that is known while compiling | the value |
| `Ident` | a name | the name |
| `Expression<T>` | a expression, that has to have the type `T` | the expression |
| `Expression` | a expression of any type | the expression |
| `#body x: Body` | the block after the call | the block |
| `#body x: {a: Body, b: Body}` | several blocks with names, use `#(x.a)` | the block |

```c
#define @ifnt(condition: Expression<bool>, #body body: {then: Body, else: Body}): Body
{
    #emit
    {
        if(!#(condition)) { #(body.then); }
        else { #(body.else); }
    }
}
@ifnt(a == b)
{
    then: { print("not same"); },
    else: { print("same"); }
}
```

### Expressions are evaluated once

`#define MAX(a, b) ((a) > (b) ? (a) : (b))` in C is famous for `MAX(i++, j)`. Here it is a error if a `Expression` could be evaluated more than once, unless it is marked with `#many`. Just like `mut`, it needs to be written in both the macro and the call, so it's visible to the one that reads the call:

```c
#define @while(#many condition: Expression<bool>, #body body: Body): Body
{
    #emit { while(true) { if(!#(condition)) { break; } #(body); } }
}
@while(#many a < b) { a += 1; }
```

Using it once in the `if` and once in the `else` is fine, since only one of them runs. In a generated loop it needs `#many`. If you only want the value, then store it in a variable in the macro.

### Changing a argument

A macro that changes a argument needs `mut` in both the macro and the call, just like a function. It is written after `#many`:

```c
#define @swap(#many mut a: Expression, #many mut b: Expression): Body
{
    #emit { let old = #(a); #(a) = #(b); #(b) = old; }
}
@swap(#many mut x, #many mut y);
```

- `#(a) = 1`, `#(a).x = 1`, `#(a)[0] = 1`, `foo(mut #(a))`, `#(a).foo()` with a `proc mut foo()` and `move #(a)` are all changes. The caller can also write `move` in the call instead.
- It works for `Ident` too, but a macro that declares the variable doesn't need `mut` to change it.
- The body doesn't need it, there the caller can see what is changed.

### Scoping

A name belongs to where it was written:

- A variable that is declared in the macro is hidden from the caller and the body, and it's never the same as one of theirs.
- Functions, types and constants in the macro are those in the file with the macro. They can be private, and the caller doesn't need to import them.
- `this` and the variables of the caller have to be arguments.

A macro can declare variables for the caller, but only if the caller has written the name:

```c
#define @load(name: Ident, path: Expression<string>): Body
{
    #emit { let #(name) = read_file(#(path)); }
}
@load(config, "settings.txt");
print(config);
```

This works since neither the macro nor `#emit` adds a scope. Write `{ { } }` after `#emit` to get one. A body always is a block, so its variables can't be used outside of it.

### return, break and continue

- Written in the macro: they are for the function or loop with the call, unless there is a loop in the generated code. A macro can be used to return early.
- `return` in the body returns from the function where it's written.
- `break` and `continue` in the body are for the loop that the macro generates around the body. If there is none then it's a error, since they would leave a loop that's outside of the macro, and maybe only some of the copies.

### Commands

What `break` and `continue` do in a body can be changed by the macro, and it can add new ones. They are like small macros that only exist in that body. Both the macro and a command are called with `@`:

```c
#define @foreach_mut(name: Ident, #many mut list: Expression, #body body: Body): Body
{
    #emit
    {
        var index = 0;
        while(index < #(list).size())
        {
            let #(name) = #(list)[index];
            #(body, commands:
            {
                remove:
                {
                    let last = #(list).size() - 1;
                    #(list)[index] = #(list)[last];
                    #(list).remove(last);
                    continue;
                },
                replace(value: Expression): { #(list)[index] = #(value); },
                continue: { index += 1; continue; }
            });
            index += 1;
        }
    }
}

@foreach_mut(ship, #many mut fleet)
{
    if(ship.fuel == 0) { @remove; }
    if(ship.is_docked) { continue; }
    @replace(refuel(ship));
}
```

A command is written in the macro, so it can use the variables in it, like `index`, and a `continue` in it is for the loop in the macro. If several macros around the call have a command with the same name, then the innermost is used. A command that uses `break` or `continue` can't be used in another loop inside of the body, since it would be for the wrong loop.

### Ignored code

A macro doesn't have to use a body or a argument. Then nothing is generated for it, but everything in it still counts as used. Otherwise `count` would be a unused variable when `is_debug` is false:

```c
#define @only_in_debug(is_enabled: bool, #body body: Body): Body
{
    if(is_enabled) { #emit(body); }
}
let count = ships.size();
@only_in_debug(is_debug) { print(string_from_int(count)); }
```

The same is true for a variable in the macro, if what reads it is in a command or a `#emit` that isn't used.

### Left for later

- Generate a `Definition` or a `Type`, so a macro can be used outside of functions.
- `Type` as a parameter.
- Call functions while compiling, and use lists there.
- Give a macro a reference to something, that only is evaluated once. `#many` is needed for `#(list)[index] = 1;` today.

### Proof of concept

Everything above works in the proof of concept compiler, except for what is left for later. The macros are replaced before the types are checked, and errors in the generated code have a note that says where the macro was used.

- Only constants, literals and operators can be used in the arguments for `int`, `bool` and `string`.
- There is no conversion for a `Expression<T>`, the type has to be the same.
- Types can't be declared in macros.
- A macro that isn't used is checked for unknown names in `#()` and wrong types in the code that runs while compiling. The generated code is only checked where the macro is used.
- Ignored code is only checked for syntax errors, not for unknown names and wrong types.
- There is a limit of 40 macros inside of each other and 100 000 steps for each function, so the compiler always stops.

### See also

- {{<link "Keywords may start with hash.md">}}
- {{<link "conditionals-are-compiletime-functions.md">}}
- {{<link "Pipeline-placeholder operator.md">}}
