---
title: 'sequence'
summary: 'Values that are calculated one at a time, when something asks for the next one.'
---

Values that are calculated one at a time, when something asks for the next one.

Nothing happens until something uses the values, like `to_array` or `for(values each value)`. A sequence is a regular value, so
a copy continues from the same place but doesn't change the original. The values can't own something, use `view` for a array
that does.

{{< api-section >}}{{< api-title >}}Example{{< /api-title >}}
{{< api-code >}}<span class="k">let</span> squares = <a href="#range_to">range</a>(<span class="m">0</span>, to: <span class="m">10</span>) |&gt; <a href="#filter-1">filter</a>([](x) =&gt; x % <span class="m">2</span> == <span class="m">0</span>) |&gt; <a href="#map-1">map</a>([](x) =&gt; x * x) |&gt; <a href="#to_array">to_array</a>;
<span class="k">#assert</span> squares.size() == <span class="m">5</span>;
<span class="k">#assert</span> squares[<span class="m">4</span>] == <span class="m">64</span>;{{< /api-code >}}
{{< /api-section >}}
{{< api-list title="Types" >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">struct</span> <a class="nf" href="#range">Range</a>{{< /api-code >}}
{{< api-text >}}
What `range` returns.
{{< /api-text >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">struct</span> <a class="nf" href="#rangewithstep">RangeWithStep</a>{{< /api-code >}}
{{< api-text >}}
What `range` with a step returns.
{{< /api-text >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">struct</span> <a class="nf" href="#counter">Counter</a>{{< /api-code >}}
{{< api-text >}}
What `count_from` returns.
{{< /api-text >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">struct</span> <a class="nf" href="#arraysequence">ArraySequence</a>&lt;T&gt;{{< /api-code >}}
{{< api-text >}}
What `sequence` returns.
{{< /api-text >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">struct</span> <a class="nf" href="#map">Map</a>&lt;S: <a href="#sequence-1">Sequence</a>&lt;T&gt;, T, R&gt;{{< /api-code >}}
{{< api-text >}}
What `map` returns.
{{< /api-text >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">struct</span> <a class="nf" href="#filter">Filter</a>&lt;S: <a href="#sequence-1">Sequence</a>&lt;T&gt;, T&gt;{{< /api-code >}}
{{< api-text >}}
What `filter` returns.
{{< /api-text >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">struct</span> <a class="nf" href="#first">First</a>&lt;S: <a href="#sequence-1">Sequence</a>&lt;T&gt;, T&gt;{{< /api-code >}}
{{< api-text >}}
What `first` returns.
{{< /api-text >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">struct</span> <a class="nf" href="#firstwhile">FirstWhile</a>&lt;S: <a href="#sequence-1">Sequence</a>&lt;T&gt;, T&gt;{{< /api-code >}}
{{< api-text >}}
What `first_while` returns.
{{< /api-text >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">struct</span> <a class="nf" href="#skip">Skip</a>&lt;S: <a href="#sequence-1">Sequence</a>&lt;T&gt;, T&gt;{{< /api-code >}}
{{< api-text >}}
What `skip` returns.
{{< /api-text >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">struct</span> <a class="nf" href="#skipwhile">SkipWhile</a>&lt;S: <a href="#sequence-1">Sequence</a>&lt;T&gt;, T&gt;{{< /api-code >}}
{{< api-text >}}
What `skip_while` returns.
{{< /api-text >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">struct</span> <a class="nf" href="#pair">Pair</a>&lt;A, B&gt;{{< /api-code >}}
{{< api-text >}}
What `zip` returns for each value.
{{< /api-text >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">struct</span> <a class="nf" href="#zip">Zip</a>&lt;S: <a href="#sequence-1">Sequence</a>&lt;A&gt;, O: <a href="#sequence-1">Sequence</a>&lt;B&gt;, A, B&gt;{{< /api-code >}}
{{< api-text >}}
What `zip` returns.
{{< /api-text >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">struct</span> <a class="nf" href="#chain">Chain</a>&lt;S: <a href="#sequence-1">Sequence</a>&lt;T&gt;, O: <a href="#sequence-1">Sequence</a>&lt;T&gt;, T&gt;{{< /api-code >}}
{{< api-text >}}
What `chain` returns.
{{< /api-text >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">struct</span> <a class="nf" href="#flatmap">FlatMap</a>&lt;S: <a href="#sequence-1">Sequence</a>&lt;T&gt;, I: <a href="#sequence-1">Sequence</a>&lt;R&gt;, T, R&gt;{{< /api-code >}}
{{< api-text >}}
What `flat_map` returns.
{{< /api-text >}}
{{< /api-entry >}}
{{< /api-list >}}
{{< api-list title="Traits" >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">trait</span> <a class="nf" href="#sequence-1">Sequence</a>&lt;T&gt;{{< /api-code >}}
{{< api-text >}}
Everything with this can be used in the functions here, and in a `for(values each value)`.
{{< /api-text >}}
{{< /api-entry >}}
{{< /api-list >}}
{{< api-list title="Functions" >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#range_to">range</a>(start: int, to end: int): <a href="#range">Range</a>{{< /api-code >}}
{{< api-text >}}
Whole numbers in order.
{{< /api-text >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#range_tostep">range</a>(start: int, to end: int, step: int): <a href="#rangewithstep">RangeWithStep</a>{{< /api-code >}}
{{< api-text >}}
Whole numbers with the same distance between them.
{{< /api-text >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#count_from">count_from</a>(start: int): <a href="#counter">Counter</a>{{< /api-code >}}
{{< api-text >}}
All whole numbers from the start.
{{< /api-text >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#sequence-2">sequence</a>&lt;T&gt;(values: <a href="{{< relref "array.md" >}}#array-1">Array</a>&lt;T&gt;): <a href="#arraysequence">ArraySequence</a>&lt;T&gt;{{< /api-code >}}
{{< api-text >}}
The values in a array.
{{< /api-text >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#view">view</a>&lt;T&gt;(values: <a href="{{< relref "array.md" >}}#array-1">Array</a>&lt;T&amp;&gt;): <a href="#arraysequence">ArraySequence</a>&lt;T*&gt;{{< /api-code >}}
{{< api-text >}}
Look at the values in a array that owns them.
{{< /api-text >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#map-1">map</a>&lt;S: <a href="#sequence-1">Sequence</a>&lt;T&gt;, T, R&gt;(source: S, _ change: (value: T) =&gt; R): <a href="#map">Map</a>&lt;S, T, R&gt;{{< /api-code >}}
{{< api-text >}}
Change each value to something else.
{{< /api-text >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#filter-1">filter</a>&lt;S: <a href="#sequence-1">Sequence</a>&lt;T&gt;, T&gt;(source: S, _ is_wanted: (value: T) =&gt; bool): <a href="#filter">Filter</a>&lt;S, T&gt;{{< /api-code >}}
{{< api-text >}}
Only the values where the function returns true.
{{< /api-text >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#first-1">first</a>&lt;S: <a href="#sequence-1">Sequence</a>&lt;T&gt;, T&gt;(source: S, _ count: int): <a href="#first">First</a>&lt;S, T&gt;{{< /api-code >}}
{{< api-text >}}
Stop after some values, or earlier if there aren't that many.
{{< /api-text >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#first_while">first_while</a>&lt;S: <a href="#sequence-1">Sequence</a>&lt;T&gt;, T&gt;(source: S, _ is_wanted: (value: T) =&gt; bool): <a href="#firstwhile">FirstWhile</a>&lt;S, T&gt;{{< /api-code >}}
{{< api-text >}}
Stop at the first value where the function returns false.
{{< /api-text >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#skip-1">skip</a>&lt;S: <a href="#sequence-1">Sequence</a>&lt;T&gt;, T&gt;(source: S, _ count: int): <a href="#skip">Skip</a>&lt;S, T&gt;{{< /api-code >}}
{{< api-text >}}
Everything except for the first values.
{{< /api-text >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#skip_while">skip_while</a>&lt;S: <a href="#sequence-1">Sequence</a>&lt;T&gt;, T&gt;(source: S, _ is_skipped: (value: T) =&gt; bool): <a href="#skipwhile">SkipWhile</a>&lt;S, T&gt;{{< /api-code >}}
{{< api-text >}}
Everything from the first value where the function returns false.
{{< /api-text >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#zip-1">zip</a>&lt;S: <a href="#sequence-1">Sequence</a>&lt;A&gt;, O: <a href="#sequence-1">Sequence</a>&lt;B&gt;, A, B&gt;(source: S, _ other: O): <a href="#zip">Zip</a>&lt;S, O, A, B&gt;{{< /api-code >}}
{{< api-text >}}
Pairs with one value from each, until one of them ends.
{{< /api-text >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#chain-1">chain</a>&lt;S: <a href="#sequence-1">Sequence</a>&lt;T&gt;, O: <a href="#sequence-1">Sequence</a>&lt;T&gt;, T&gt;(source: S, _ other: O): <a href="#chain">Chain</a>&lt;S, O, T&gt;{{< /api-code >}}
{{< api-text >}}
The values from one and then the values from the other.
{{< /api-text >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#flat_map">flat_map</a>&lt;S: <a href="#sequence-1">Sequence</a>&lt;T&gt;, I: <a href="#sequence-1">Sequence</a>&lt;R&gt;, T, R&gt;(...){{< /api-code >}}
{{< api-text >}}
Change each value to a sequence, and use all of the values in those.
{{< /api-text >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#sort">sort</a>&lt;S: <a href="#sequence-1">Sequence</a>&lt;T&gt;, T&gt;(source: S, by is_before: (a: T, b: T) =&gt; bool): <a href="#arraysequence">ArraySequence</a>&lt;T&gt;{{< /api-code >}}
{{< api-text >}}
Goes through all of the values directly.
{{< /api-text >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#to_array">to_array</a>&lt;S: <a href="#sequence-1">Sequence</a>&lt;T&gt;, T&gt;(source: S): <a href="{{< relref "array.md" >}}#array-1">Array</a>&lt;T&gt;{{< /api-code >}}
{{< api-text >}}
Calculate all values, and store them in a array.
{{< /api-text >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#reduce">reduce</a>&lt;S: <a href="#sequence-1">Sequence</a>&lt;T&gt;, T, R&gt;(...){{< /api-code >}}
{{< api-text >}}
Combine all values to one.
{{< /api-text >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#count">count</a>&lt;S: <a href="#sequence-1">Sequence</a>&lt;T&gt;, T&gt;(source: S): int{{< /api-code >}}
{{< api-text >}}
How many values there are.
{{< /api-text >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#any">any</a>&lt;S: <a href="#sequence-1">Sequence</a>&lt;T&gt;, T&gt;(source: S, _ is_true: (value: T) =&gt; bool): bool{{< /api-code >}}
{{< api-text >}}
Is the function true for at least one of the values?
{{< /api-text >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#all">all</a>&lt;S: <a href="#sequence-1">Sequence</a>&lt;T&gt;, T&gt;(source: S, _ is_true: (value: T) =&gt; bool): bool{{< /api-code >}}
{{< api-text >}}
Is the function true for all values? It is if there are none.
{{< /api-text >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#find">find</a>&lt;S: <a href="#sequence-1">Sequence</a>&lt;T&gt;, T&gt;(source: S, _ is_wanted: (value: T) =&gt; bool): <a href="{{< relref "optional.md" >}}#optional-1">Optional</a>&lt;T&gt;{{< /api-code >}}
{{< api-text >}}
The first value where the function returns true.
{{< /api-text >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">func</span> <a class="nf" href="#group">group</a>&lt;S: <a href="#sequence-1">Sequence</a>&lt;T&gt;, T, K&gt;(source: S, by find_key: (value: T) =&gt; K): <a href="{{< relref "dictionary.md" >}}#dictionary-1">Dictionary</a>&lt;K, <a href="{{< relref "array.md" >}}#array-1">Array</a>&lt;T&gt;&gt;{{< /api-code >}}
{{< api-text >}}
All values with the same key, in the same order as before.
{{< /api-text >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">proc</span> <a class="nf" href="#for_each">for_each</a>&lt;S: <a href="#sequence-1">Sequence</a>&lt;T&gt;, T&gt;(source: S, _ action: (value: T) =&gt; void){{< /api-code >}}
{{< api-text >}}
The same as a for each, but at the end of a pipeline.
{{< /api-text >}}
{{< /api-entry >}}
{{< /api-list >}}

## Types in detail

{{< api-item id="range" name="Range" >}}
{{< api-code >}}<span class="k">struct</span> <span class="nf">Range</span>
&#123;
    at: int;
    end: int;
}{{< /api-code >}}
{{< api-text >}}
What `range` returns.
{{< /api-text >}}
{{< api-item id="rangenext" name="Range.next" >}}
{{< api-code >}}<span class="k">proc</span> <span class="k">mut</span> <span class="nf">next</span>(): <a href="{{< relref "optional.md" >}}#optional-1">Optional</a>&lt;int&gt;{{< /api-code >}}
{{< /api-item >}}
{{< /api-item >}}
{{< api-item id="rangewithstep" name="RangeWithStep" >}}
{{< api-code >}}<span class="k">struct</span> <span class="nf">RangeWithStep</span>
&#123;
    at: int;
    end: int;
    step: int;
}{{< /api-code >}}
{{< api-text >}}
What `range` with a step returns.
{{< /api-text >}}
{{< api-item id="rangewithstepnext" name="RangeWithStep.next" >}}
{{< api-code >}}<span class="k">proc</span> <span class="k">mut</span> <span class="nf">next</span>(): <a href="{{< relref "optional.md" >}}#optional-1">Optional</a>&lt;int&gt;{{< /api-code >}}
{{< /api-item >}}
{{< /api-item >}}
{{< api-item id="counter" name="Counter" >}}
{{< api-code >}}<span class="k">struct</span> <span class="nf">Counter</span>
&#123;
    at: int;
}{{< /api-code >}}
{{< api-text >}}
What `count_from` returns.
{{< /api-text >}}
{{< api-item id="counternext" name="Counter.next" >}}
{{< api-code >}}<span class="k">proc</span> <span class="k">mut</span> <span class="nf">next</span>(): <a href="{{< relref "optional.md" >}}#optional-1">Optional</a>&lt;int&gt;{{< /api-code >}}
{{< /api-item >}}
{{< /api-item >}}
{{< api-item id="arraysequence" name="ArraySequence" >}}
{{< api-code >}}<span class="k">struct</span> <span class="nf">ArraySequence</span>&lt;T&gt;
&#123;
    get_value: (index: int) =&gt; T;
    at: int;
    end: int;
}{{< /api-code >}}
{{< api-text >}}
What `sequence` returns.
{{< /api-text >}}
{{< api-item id="arraysequencenext" name="ArraySequence.next" >}}
{{< api-code >}}<span class="k">proc</span> <span class="k">mut</span> <span class="nf">next</span>(): <a href="{{< relref "optional.md" >}}#optional-1">Optional</a>&lt;T&gt;{{< /api-code >}}
{{< /api-item >}}
{{< /api-item >}}
{{< api-item id="map" name="Map" >}}
{{< api-code >}}<span class="k">struct</span> <span class="nf">Map</span>&lt;S: <a href="#sequence-1">Sequence</a>&lt;T&gt;, T, R&gt;
&#123;
    source: S;
    change: (value: T) =&gt; R;
}{{< /api-code >}}
{{< api-text >}}
What `map` returns.
{{< /api-text >}}
{{< api-item id="mapnext" name="Map.next" >}}
{{< api-code >}}<span class="k">proc</span> <span class="k">mut</span> <span class="nf">next</span>(): <a href="{{< relref "optional.md" >}}#optional-1">Optional</a>&lt;R&gt;{{< /api-code >}}
{{< /api-item >}}
{{< /api-item >}}
{{< api-item id="filter" name="Filter" >}}
{{< api-code >}}<span class="k">struct</span> <span class="nf">Filter</span>&lt;S: <a href="#sequence-1">Sequence</a>&lt;T&gt;, T&gt;
&#123;
    source: S;
    is_wanted: (value: T) =&gt; bool;
}{{< /api-code >}}
{{< api-text >}}
What `filter` returns.
{{< /api-text >}}
{{< api-item id="filternext" name="Filter.next" >}}
{{< api-code >}}<span class="k">proc</span> <span class="k">mut</span> <span class="nf">next</span>(): <a href="{{< relref "optional.md" >}}#optional-1">Optional</a>&lt;T&gt;{{< /api-code >}}
{{< /api-item >}}
{{< /api-item >}}
{{< api-item id="first" name="First" >}}
{{< api-code >}}<span class="k">struct</span> <span class="nf">First</span>&lt;S: <a href="#sequence-1">Sequence</a>&lt;T&gt;, T&gt;
&#123;
    source: S;
    left: int;
}{{< /api-code >}}
{{< api-text >}}
What `first` returns.
{{< /api-text >}}
{{< api-item id="firstnext" name="First.next" >}}
{{< api-code >}}<span class="k">proc</span> <span class="k">mut</span> <span class="nf">next</span>(): <a href="{{< relref "optional.md" >}}#optional-1">Optional</a>&lt;T&gt;{{< /api-code >}}
{{< /api-item >}}
{{< /api-item >}}
{{< api-item id="firstwhile" name="FirstWhile" >}}
{{< api-code >}}<span class="k">struct</span> <span class="nf">FirstWhile</span>&lt;S: <a href="#sequence-1">Sequence</a>&lt;T&gt;, T&gt;
&#123;
    source: S;
    is_wanted: (value: T) =&gt; bool;
    is_done: bool;
}{{< /api-code >}}
{{< api-text >}}
What `first_while` returns.
{{< /api-text >}}
{{< api-item id="firstwhilenext" name="FirstWhile.next" >}}
{{< api-code >}}<span class="k">proc</span> <span class="k">mut</span> <span class="nf">next</span>(): <a href="{{< relref "optional.md" >}}#optional-1">Optional</a>&lt;T&gt;{{< /api-code >}}
{{< /api-item >}}
{{< /api-item >}}
{{< api-item id="skip" name="Skip" >}}
{{< api-code >}}<span class="k">struct</span> <span class="nf">Skip</span>&lt;S: <a href="#sequence-1">Sequence</a>&lt;T&gt;, T&gt;
&#123;
    source: S;
    left: int;
}{{< /api-code >}}
{{< api-text >}}
What `skip` returns.
{{< /api-text >}}
{{< api-item id="skipnext" name="Skip.next" >}}
{{< api-code >}}<span class="k">proc</span> <span class="k">mut</span> <span class="nf">next</span>(): <a href="{{< relref "optional.md" >}}#optional-1">Optional</a>&lt;T&gt;{{< /api-code >}}
{{< /api-item >}}
{{< /api-item >}}
{{< api-item id="skipwhile" name="SkipWhile" >}}
{{< api-code >}}<span class="k">struct</span> <span class="nf">SkipWhile</span>&lt;S: <a href="#sequence-1">Sequence</a>&lt;T&gt;, T&gt;
&#123;
    source: S;
    is_skipped: (value: T) =&gt; bool;
    is_started: bool;
}{{< /api-code >}}
{{< api-text >}}
What `skip_while` returns.
{{< /api-text >}}
{{< api-item id="skipwhilenext" name="SkipWhile.next" >}}
{{< api-code >}}<span class="k">proc</span> <span class="k">mut</span> <span class="nf">next</span>(): <a href="{{< relref "optional.md" >}}#optional-1">Optional</a>&lt;T&gt;{{< /api-code >}}
{{< /api-item >}}
{{< /api-item >}}
{{< api-item id="pair" name="Pair" >}}
{{< api-code >}}<span class="k">struct</span> <span class="nf">Pair</span>&lt;A, B&gt;
&#123;
    first: A;
    second: B;
}{{< /api-code >}}
{{< api-text >}}
What `zip` returns for each value.
{{< /api-text >}}
{{< /api-item >}}
{{< api-item id="zip" name="Zip" >}}
{{< api-code >}}<span class="k">struct</span> <span class="nf">Zip</span>&lt;S: <a href="#sequence-1">Sequence</a>&lt;A&gt;, O: <a href="#sequence-1">Sequence</a>&lt;B&gt;, A, B&gt;
&#123;
    source: S;
    other: O;
}{{< /api-code >}}
{{< api-text >}}
What `zip` returns.
{{< /api-text >}}
{{< api-item id="zipnext" name="Zip.next" >}}
{{< api-code >}}<span class="k">proc</span> <span class="k">mut</span> <span class="nf">next</span>(): <a href="{{< relref "optional.md" >}}#optional-1">Optional</a>&lt;<a href="#pair">Pair</a>&lt;A, B&gt;&gt;{{< /api-code >}}
{{< /api-item >}}
{{< /api-item >}}
{{< api-item id="chain" name="Chain" >}}
{{< api-code >}}<span class="k">struct</span> <span class="nf">Chain</span>&lt;S: <a href="#sequence-1">Sequence</a>&lt;T&gt;, O: <a href="#sequence-1">Sequence</a>&lt;T&gt;, T&gt;
&#123;
    source: S;
    other: O;
    is_first_done: bool;
}{{< /api-code >}}
{{< api-text >}}
What `chain` returns.
{{< /api-text >}}
{{< api-item id="chainnext" name="Chain.next" >}}
{{< api-code >}}<span class="k">proc</span> <span class="k">mut</span> <span class="nf">next</span>(): <a href="{{< relref "optional.md" >}}#optional-1">Optional</a>&lt;T&gt;{{< /api-code >}}
{{< /api-item >}}
{{< /api-item >}}
{{< api-item id="flatmap" name="FlatMap" >}}
{{< api-code >}}<span class="k">struct</span> <span class="nf">FlatMap</span>&lt;S: <a href="#sequence-1">Sequence</a>&lt;T&gt;, I: <a href="#sequence-1">Sequence</a>&lt;R&gt;, T, R&gt;
&#123;
    source: S;
    change: (value: T) =&gt; I;
    inner: <a href="{{< relref "optional.md" >}}#optional-1">Optional</a>&lt;I&gt;;
}{{< /api-code >}}
{{< api-text >}}
What `flat_map` returns.
{{< /api-text >}}
{{< api-item id="flatmapnext" name="FlatMap.next" >}}
{{< api-code >}}<span class="k">proc</span> <span class="k">mut</span> <span class="nf">next</span>(): <a href="{{< relref "optional.md" >}}#optional-1">Optional</a>&lt;R&gt;{{< /api-code >}}
{{< /api-item >}}
{{< /api-item >}}

## Traits in detail

{{< api-item id="sequence-1" name="Sequence" >}}
{{< api-code >}}<span class="k">trait</span> <span class="nf">Sequence</span>&lt;T&gt;{{< /api-code >}}
{{< api-text >}}
Everything with this can be used in the functions here, and in a `for(values each value)`.
{{< /api-text >}}
{{< api-section >}}{{< api-title >}}Parameters{{< /api-title >}}
{{< api-row >}}{{< api-name >}}<code>T</code>{{< /api-name >}}
{{< api-text >}}
the type of the values
{{< /api-text >}}
{{< /api-row >}}
{{< /api-section >}}
{{< api-item id="sequencenext" name="Sequence.next" >}}
{{< api-code >}}<span class="k">proc</span> <span class="k">mut</span> <span class="nf">next</span>(): <a href="{{< relref "optional.md" >}}#optional-1">Optional</a>&lt;T&gt;{{< /api-code >}}
{{< api-text >}}
Nothing means that there are no more values.
{{< /api-text >}}
{{< /api-item >}}
{{< /api-item >}}

## Functions in detail

{{< api-item id="range_to" name="range(_:to:)" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">range</span>(start: int, to end: int): <a href="#range">Range</a>{{< /api-code >}}
{{< api-text >}}
Whole numbers in order.
{{< /api-text >}}
{{< api-section >}}{{< api-title >}}Parameters{{< /api-title >}}
{{< api-row >}}{{< api-name >}}<code>start</code>{{< /api-name >}}
{{< api-text >}}
the first value
{{< /api-text >}}
{{< /api-row >}}
{{< api-row >}}{{< api-name >}}<code>to:</code> (<code>end</code>){{< /api-name >}}
{{< api-text >}}
the value to stop before, it isn't included
{{< /api-text >}}
{{< /api-row >}}
{{< /api-section >}}
{{< api-section >}}{{< api-title >}}Returns{{< /api-title >}}
{{< api-text >}}
a sequence that is empty if start >= end
{{< /api-text >}}
{{< /api-section >}}
{{< api-section >}}{{< api-title >}}See also{{< /api-title >}}
{{< api-row >}}{{< api-name >}}<a href="#count_from"><code>count_from</code></a>{{< /api-name >}}
{{< /api-row >}}
{{< /api-section >}}
{{< api-section >}}{{< api-title >}}Example{{< /api-title >}}
{{< api-code >}}<span class="k">#assert</span> (<a href="#range_to">range</a>(<span class="m">1</span>, to: <span class="m">4</span>) |&gt; <a href="#count">count</a>) == <span class="m">3</span>;
<span class="k">#assert</span> (<a href="#range_to">range</a>(<span class="m">4</span>, to: <span class="m">1</span>) |&gt; <a href="#count">count</a>) == <span class="m">0</span>;{{< /api-code >}}
{{< /api-section >}}
{{< /api-item >}}
{{< api-item id="range_tostep" name="range(_:to:step:)" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">range</span>(start: int, to end: int, step: int): <a href="#rangewithstep">RangeWithStep</a>{{< /api-code >}}
{{< api-text >}}
Whole numbers with the same distance between them.
{{< /api-text >}}
{{< api-section >}}{{< api-title >}}Parameters{{< /api-title >}}
{{< api-row >}}{{< api-name >}}<code>start</code>{{< /api-name >}}
{{< api-text >}}
the first value
{{< /api-text >}}
{{< /api-row >}}
{{< api-row >}}{{< api-name >}}<code>to:</code> (<code>end</code>){{< /api-name >}}
{{< api-text >}}
the value to stop before, it isn't included
{{< /api-text >}}
{{< /api-row >}}
{{< api-row >}}{{< api-name >}}<code>step</code>{{< /api-name >}}
{{< api-text >}}
what to add each time, less than 0 to count down
{{< /api-text >}}
{{< /api-row >}}
{{< /api-section >}}
{{< api-section >}}{{< api-title >}}Returns{{< /api-title >}}
{{< api-text >}}
a sequence that is empty if the end is in the other direction
{{< /api-text >}}
{{< /api-section >}}
{{< api-section >}}{{< api-title >}}Example{{< /api-title >}}
{{< api-code >}}<span class="k">#assert</span> (<a href="#range_to">range</a>(<span class="m">0</span>, to: <span class="m">10</span>, step: <span class="m">4</span>) |&gt; <a href="#to_array">to_array</a> |&gt; $[<span class="m">2</span>]) == <span class="m">8</span>;
<span class="k">#assert</span> (<a href="#range_to">range</a>(<span class="m">3</span>, to: <span class="m">0</span>, step: -<span class="m">1</span>) |&gt; <a href="#count">count</a>) == <span class="m">3</span>;{{< /api-code >}}
{{< /api-section >}}
{{< /api-item >}}
{{< api-item id="count_from" name="count_from" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">count_from</span>(start: int): <a href="#counter">Counter</a>{{< /api-code >}}
{{< api-text >}}
All whole numbers from the start. This never ends, so use it with something like `first`.
{{< /api-text >}}
{{< api-section >}}{{< api-title >}}See also{{< /api-title >}}
{{< api-row >}}{{< api-name >}}<a href="#range_to"><code>range</code></a>{{< /api-name >}}
{{< /api-row >}}
{{< /api-section >}}
{{< api-section >}}{{< api-title >}}Example{{< /api-title >}}
{{< api-code >}}<span class="k">#assert</span> (<a href="#count_from">count_from</a>(<span class="m">5</span>) |&gt; <a href="#skip-1">skip</a>(<span class="m">2</span>) |&gt; <a href="#first-1">first</a>(<span class="m">1</span>) |&gt; <a href="#to_array">to_array</a> |&gt; $[<span class="m">0</span>]) == <span class="m">7</span>;{{< /api-code >}}
{{< /api-section >}}
{{< /api-item >}}
{{< api-item id="sequence-2" name="sequence" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">sequence</span>&lt;T&gt;(values: <a href="{{< relref "array.md" >}}#array-1">Array</a>&lt;T&gt;): <a href="#arraysequence">ArraySequence</a>&lt;T&gt;{{< /api-code >}}
{{< api-text >}}
The values in a array. This copies the array.
{{< /api-text >}}
{{< api-section >}}{{< api-title >}}See also{{< /api-title >}}
{{< api-row >}}{{< api-name >}}<a href="#view"><code>view</code></a>{{< /api-name >}}
{{< api-text >}}
for a array that owns the values
{{< /api-text >}}
{{< /api-row >}}
{{< /api-section >}}
{{< /api-item >}}
{{< api-item id="view" name="view" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">view</span>&lt;T&gt;(values: <a href="{{< relref "array.md" >}}#array-1">Array</a>&lt;T&amp;&gt;): <a href="#arraysequence">ArraySequence</a>&lt;T*&gt;{{< /api-code >}}
{{< api-text >}}
Look at the values in a array that owns them. The array still owns them, so it has to exist for as long as the sequence is used.
{{< /api-text >}}
{{< api-section >}}{{< api-title >}}Example{{< /api-title >}}
{{< api-code >}}<span class="k">from</span> array <span class="k">import</span> <a href="{{< relref "array.md" >}}#array-1">Array</a>;
<span class="k">from</span> memory <span class="k">import</span> new, free;

<span class="k">var</span> values = <a href="{{< relref "array.md" >}}#array-1">Array</a>&lt;int&amp;&gt; [new(<span class="m">1</span>), new(<span class="m">2</span>)];
<span class="k">#assert</span> <a href="#view">view</a>(values) |&gt; <a href="#any">any</a>([](x) =&gt; *x == <span class="m">2</span>);
<span class="k">for</span>(move values each value) &#123; free(move value); }{{< /api-code >}}
{{< /api-section >}}
{{< /api-item >}}
{{< api-item id="map-1" name="map" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">map</span>&lt;S: <a href="#sequence-1">Sequence</a>&lt;T&gt;, T, R&gt;(source: S, _ change: (value: T) =&gt; R): <a href="#map">Map</a>&lt;S, T, R&gt;{{< /api-code >}}
{{< api-text >}}
Change each value to something else.
{{< /api-text >}}
{{< api-section >}}{{< api-title >}}Parameters{{< /api-title >}}
{{< api-row >}}{{< api-name >}}<code>source</code>{{< /api-name >}}
{{< api-text >}}
the values to change
{{< /api-text >}}
{{< /api-row >}}
{{< api-row >}}{{< api-name >}}<code>change</code> (without a name){{< /api-name >}}
{{< api-text >}}
called once for each value, when it is needed
{{< /api-text >}}
{{< /api-row >}}
{{< /api-section >}}
{{< api-section >}}{{< api-title >}}Example{{< /api-title >}}
{{< api-code >}}<span class="k">#assert</span> (<a href="#range_to">range</a>(<span class="m">1</span>, to: <span class="m">4</span>) |&gt; <a href="#map-1">map</a>([](x) =&gt; <span class="s">f&#34;</span><span class="s"></span>&#123;x}<span class="s">, </span><span class="s">&#34;</span>) |&gt; <a href="#reduce">reduce</a>(<span class="k">from</span>: <span class="s">&#34;&#34;</span>, [](text, x) =&gt; text + x)) == <span class="s">&#34;1, 2, 3, &#34;</span>;{{< /api-code >}}
{{< /api-section >}}
{{< /api-item >}}
{{< api-item id="filter-1" name="filter" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">filter</span>&lt;S: <a href="#sequence-1">Sequence</a>&lt;T&gt;, T&gt;(source: S, _ is_wanted: (value: T) =&gt; bool): <a href="#filter">Filter</a>&lt;S, T&gt;{{< /api-code >}}
{{< api-text >}}
Only the values where the function returns true.
{{< /api-text >}}
{{< api-section >}}{{< api-title >}}See also{{< /api-title >}}
{{< api-row >}}{{< api-name >}}<a href="#find"><code>find</code></a>{{< /api-name >}}
{{< api-text >}}
for only the first one
{{< /api-text >}}
{{< /api-row >}}
{{< /api-section >}}
{{< api-section >}}{{< api-title >}}Example{{< /api-title >}}
{{< api-code >}}<span class="k">#assert</span> (<a href="#range_to">range</a>(<span class="m">0</span>, to: <span class="m">10</span>) |&gt; <a href="#filter-1">filter</a>([](x) =&gt; x &gt; <span class="m">6</span>) |&gt; <a href="#count">count</a>) == <span class="m">3</span>;{{< /api-code >}}
{{< /api-section >}}
{{< /api-item >}}
{{< api-item id="first-1" name="first" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">first</span>&lt;S: <a href="#sequence-1">Sequence</a>&lt;T&gt;, T&gt;(source: S, _ count: int): <a href="#first">First</a>&lt;S, T&gt;{{< /api-code >}}
{{< api-text >}}
Stop after some values, or earlier if there aren't that many.
{{< /api-text >}}
{{< /api-item >}}
{{< api-item id="first_while" name="first_while" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">first_while</span>&lt;S: <a href="#sequence-1">Sequence</a>&lt;T&gt;, T&gt;(source: S, _ is_wanted: (value: T) =&gt; bool): <a href="#firstwhile">FirstWhile</a>&lt;S, T&gt;{{< /api-code >}}
{{< api-text >}}
Stop at the first value where the function returns false.
{{< /api-text >}}
{{< /api-item >}}
{{< api-item id="skip-1" name="skip" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">skip</span>&lt;S: <a href="#sequence-1">Sequence</a>&lt;T&gt;, T&gt;(source: S, _ count: int): <a href="#skip">Skip</a>&lt;S, T&gt;{{< /api-code >}}
{{< api-text >}}
Everything except for the first values.
{{< /api-text >}}
{{< /api-item >}}
{{< api-item id="skip_while" name="skip_while" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">skip_while</span>&lt;S: <a href="#sequence-1">Sequence</a>&lt;T&gt;, T&gt;(source: S, _ is_skipped: (value: T) =&gt; bool): <a href="#skipwhile">SkipWhile</a>&lt;S, T&gt;{{< /api-code >}}
{{< api-text >}}
Everything from the first value where the function returns false.
{{< /api-text >}}
{{< /api-item >}}
{{< api-item id="zip-1" name="zip" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">zip</span>&lt;S: <a href="#sequence-1">Sequence</a>&lt;A&gt;, O: <a href="#sequence-1">Sequence</a>&lt;B&gt;, A, B&gt;(source: S, _ other: O): <a href="#zip">Zip</a>&lt;S, O, A, B&gt;{{< /api-code >}}
{{< api-text >}}
Pairs with one value from each, until one of them ends.
{{< /api-text >}}
{{< api-section >}}{{< api-title >}}Example: numbered values{{< /api-title >}}
{{< api-code >}}<span class="k">from</span> array <span class="k">import</span> <a href="{{< relref "array.md" >}}#array-1">Array</a>;

<span class="k">let</span> names = <a href="{{< relref "array.md" >}}#array-1">Array</a> [<span class="s">&#34;a&#34;</span>, <span class="s">&#34;b&#34;</span>];
<span class="k">for</span>(<a href="#count_from">count_from</a>(<span class="m">1</span>) |&gt; <a href="#zip-1">zip</a>(<a href="#sequence-2">sequence</a>(names)) each pair)
&#123;
    <span class="k">#assert</span> names[pair.first - <span class="m">1</span>] == pair.second;
}{{< /api-code >}}
{{< /api-section >}}
{{< /api-item >}}
{{< api-item id="chain-1" name="chain" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">chain</span>&lt;S: <a href="#sequence-1">Sequence</a>&lt;T&gt;, O: <a href="#sequence-1">Sequence</a>&lt;T&gt;, T&gt;(source: S, _ other: O): <a href="#chain">Chain</a>&lt;S, O, T&gt;{{< /api-code >}}
{{< api-text >}}
The values from one and then the values from the other.
{{< /api-text >}}
{{< /api-item >}}
{{< api-item id="flat_map" name="flat_map" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">flat_map</span>&lt;S: <a href="#sequence-1">Sequence</a>&lt;T&gt;, I: <a href="#sequence-1">Sequence</a>&lt;R&gt;, T, R&gt;(
    source: S,
    _ change: (value: T) =&gt; I
): <a href="#flatmap">FlatMap</a>&lt;S, I, T, R&gt;{{< /api-code >}}
{{< api-text >}}
Change each value to a sequence, and use all of the values in those.
{{< /api-text >}}
{{< /api-item >}}
{{< api-item id="sort" name="sort" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">sort</span>&lt;S: <a href="#sequence-1">Sequence</a>&lt;T&gt;, T&gt;(source: S, by is_before: (a: T, b: T) =&gt; bool): <a href="#arraysequence">ArraySequence</a>&lt;T&gt;{{< /api-code >}}
{{< api-text >}}
Goes through all of the values directly. Values that are the same keep their order.
{{< /api-text >}}
{{< api-section >}}{{< api-title >}}Parameters{{< /api-title >}}
{{< api-row >}}{{< api-name >}}<code>source</code>{{< /api-name >}}
{{< api-text >}}
the values to sort
{{< /api-text >}}
{{< /api-row >}}
{{< api-row >}}{{< api-name >}}<code>by:</code> (<code>is_before</code>){{< /api-name >}}
{{< api-text >}}
should `a` be before `b`? It has to be false if they are the same
{{< /api-text >}}
{{< /api-row >}}
{{< /api-section >}}
{{< api-section >}}{{< api-title >}}Example{{< /api-title >}}
{{< api-code >}}<span class="k">from</span> array <span class="k">import</span> <a href="{{< relref "array.md" >}}#array-1">Array</a>;

<span class="k">let</span> sorted = <a href="{{< relref "array.md" >}}#array-1">Array</a> [<span class="m">3</span>, <span class="m">1</span>, <span class="m">2</span>] |&gt; <a href="#sequence-2">sequence</a> |&gt; <a href="#sort">sort</a>(by: [](a, b) =&gt; a &lt; b) |&gt; <a href="#to_array">to_array</a>;
<span class="k">#assert</span> sorted[<span class="m">0</span>] == <span class="m">1</span> &amp;&amp; sorted[<span class="m">1</span>] == <span class="m">2</span> &amp;&amp; sorted[<span class="m">2</span>] == <span class="m">3</span>;{{< /api-code >}}
{{< /api-section >}}
{{< /api-item >}}
{{< api-item id="to_array" name="to_array" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">to_array</span>&lt;S: <a href="#sequence-1">Sequence</a>&lt;T&gt;, T&gt;(source: S): <a href="{{< relref "array.md" >}}#array-1">Array</a>&lt;T&gt;{{< /api-code >}}
{{< api-text >}}
Calculate all values, and store them in a array.
{{< /api-text >}}
{{< /api-item >}}
{{< api-item id="reduce" name="reduce" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">reduce</span>&lt;S: <a href="#sequence-1">Sequence</a>&lt;T&gt;, T, R&gt;(
    source: S,
    <span class="k">from</span> start: R,
    _ combine: (result: R, value: T) =&gt; R
): R{{< /api-code >}}
{{< api-text >}}
Combine all values to one.
{{< /api-text >}}
{{< api-section >}}{{< api-title >}}Parameters{{< /api-title >}}
{{< api-row >}}{{< api-name >}}<code>source</code>{{< /api-name >}}
{{< api-text >}}
the values to combine
{{< /api-text >}}
{{< /api-row >}}
{{< api-row >}}{{< api-name >}}<code>from:</code> (<code>start</code>){{< /api-name >}}
{{< api-text >}}
the result if there are no values
{{< /api-text >}}
{{< /api-row >}}
{{< api-row >}}{{< api-name >}}<code>combine</code> (without a name){{< /api-name >}}
{{< api-text >}}
gets the result so far and the next value, and returns the new result
{{< /api-text >}}
{{< /api-row >}}
{{< /api-section >}}
{{< api-section >}}{{< api-title >}}Example{{< /api-title >}}
{{< api-code >}}<span class="k">#assert</span> (<a href="#range_to">range</a>(<span class="m">1</span>, to: <span class="m">5</span>) |&gt; <a href="#reduce">reduce</a>(<span class="k">from</span>: <span class="m">1</span>, [](result, x) =&gt; result * x)) == <span class="m">24</span>;{{< /api-code >}}
{{< /api-section >}}
{{< /api-item >}}
{{< api-item id="count" name="count" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">count</span>&lt;S: <a href="#sequence-1">Sequence</a>&lt;T&gt;, T&gt;(source: S): int{{< /api-code >}}
{{< api-text >}}
How many values there are. This goes through all of them.
{{< /api-text >}}
{{< /api-item >}}
{{< api-item id="any" name="any" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">any</span>&lt;S: <a href="#sequence-1">Sequence</a>&lt;T&gt;, T&gt;(source: S, _ is_true: (value: T) =&gt; bool): bool{{< /api-code >}}
{{< api-text >}}
Is the function true for at least one of the values?
{{< /api-text >}}
{{< /api-item >}}
{{< api-item id="all" name="all" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">all</span>&lt;S: <a href="#sequence-1">Sequence</a>&lt;T&gt;, T&gt;(source: S, _ is_true: (value: T) =&gt; bool): bool{{< /api-code >}}
{{< api-text >}}
Is the function true for all values? It is if there are none.
{{< /api-text >}}
{{< /api-item >}}
{{< api-item id="find" name="find" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">find</span>&lt;S: <a href="#sequence-1">Sequence</a>&lt;T&gt;, T&gt;(source: S, _ is_wanted: (value: T) =&gt; bool): <a href="{{< relref "optional.md" >}}#optional-1">Optional</a>&lt;T&gt;{{< /api-code >}}
{{< api-text >}}
The first value where the function returns true.
{{< /api-text >}}
{{< api-section >}}{{< api-title >}}Returns{{< /api-title >}}
{{< api-text >}}
nothing if there is no such value
{{< /api-text >}}
{{< /api-section >}}
{{< api-section >}}{{< api-title >}}Example{{< /api-title >}}
{{< api-code >}}<span class="k">#assert</span> (<a href="#range_to">range</a>(<span class="m">0</span>, to: <span class="m">10</span>) |&gt; <a href="#find">find</a>([](x) =&gt; x * x &gt; <span class="m">20</span>) |&gt; $.get_or(<span class="m">0</span>)) == <span class="m">5</span>;
<span class="k">#assert</span> (<a href="#range_to">range</a>(<span class="m">0</span>, to: <span class="m">10</span>) |&gt; <a href="#find">find</a>([](x) =&gt; x &lt; <span class="m">0</span>) |&gt; $.has_value()) == <span class="k">false</span>;{{< /api-code >}}
{{< /api-section >}}
{{< /api-item >}}
{{< api-item id="group" name="group" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">group</span>&lt;S: <a href="#sequence-1">Sequence</a>&lt;T&gt;, T, K&gt;(source: S, by find_key: (value: T) =&gt; K): <a href="{{< relref "dictionary.md" >}}#dictionary-1">Dictionary</a>&lt;K, <a href="{{< relref "array.md" >}}#array-1">Array</a>&lt;T&gt;&gt;{{< /api-code >}}
{{< api-text >}}
All values with the same key, in the same order as before.
{{< /api-text >}}
{{< /api-item >}}
{{< api-item id="for_each" name="for_each" >}}
{{< api-code >}}<span class="k">proc</span> <span class="nf">for_each</span>&lt;S: <a href="#sequence-1">Sequence</a>&lt;T&gt;, T&gt;(source: S, _ action: (value: T) =&gt; void){{< /api-code >}}
{{< api-text >}}
The same as a for each, but at the end of a pipeline.
{{< /api-text >}}
{{< /api-item >}}
