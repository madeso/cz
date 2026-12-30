---
title: 'random'
summary: 'Random values.'
---

Random values.

They are different each time the program runs, unless `set_seed` is called. In a `#test` the seed is set by the program that runs the tests,
and it is a part of the output if something fails.

{{< api-list title="Functions" >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">proc</span> <a class="nf" href="#set_seed">set_seed</a>(seed: int){{< /api-code >}}
{{< api-text >}}
The values after this are always the same for the same seed.
{{< /api-text >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">proc</span> <a class="nf" href="#random_int">random_int</a>(min: int, to end: int): int{{< /api-code >}}
{{< api-text >}}
A random whole number.
{{< /api-text >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">proc</span> <a class="nf" href="#random_float">random_float</a>(min: float, to end: float): float{{< /api-code >}}
{{< api-text >}}
A random number.
{{< /api-text >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">proc</span> <a class="nf" href="#random_ints">random_ints</a>(count: int, <span class="k">from</span> min: int, to end: int): <a href="{{< relref "array.md" >}}#array-1">Array</a>&lt;int&gt;{{< /api-code >}}
{{< api-text >}}
Several random whole numbers, the same value can be there more than once.
{{< /api-text >}}
{{< /api-entry >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">proc</span> <a class="nf" href="#random_floats">random_floats</a>(count: int, <span class="k">from</span> min: float, to end: float): <a href="{{< relref "array.md" >}}#array-1">Array</a>&lt;float&gt;{{< /api-code >}}
{{< api-text >}}
Several random numbers.
{{< /api-text >}}
{{< /api-entry >}}
{{< /api-list >}}

## Functions in detail

{{< api-item id="set_seed" name="set_seed" >}}
{{< api-code >}}<span class="k">proc</span> <span class="nf">set_seed</span>(seed: int){{< /api-code >}}
{{< api-text >}}
The values after this are always the same for the same seed.
{{< /api-text >}}
{{< /api-item >}}
{{< api-item id="random_int" name="random_int" >}}
{{< api-code >}}<span class="k">proc</span> <span class="nf">random_int</span>(min: int, to end: int): int{{< /api-code >}}
{{< api-text >}}
A random whole number.
{{< /api-text >}}
{{< api-section >}}{{< api-title >}}Parameters{{< /api-title >}}
{{< api-row >}}{{< api-name >}}<code>min</code>{{< /api-name >}}
{{< api-text >}}
the smallest value
{{< /api-text >}}
{{< /api-row >}}
{{< api-row >}}{{< api-name >}}<code>to:</code> (<code>end</code>){{< /api-name >}}
{{< api-text >}}
the value isn't included, so this has to be larger than min
{{< /api-text >}}
{{< /api-row >}}
{{< /api-section >}}
{{< api-section >}}{{< api-title >}}Example{{< /api-title >}}
{{< api-code >}}<span class="k">let</span> dice = <a href="#random_int">random_int</a>(<span class="m">1</span>, to: <span class="m">7</span>);
<span class="k">#assert</span> dice &gt;= <span class="m">1</span> &amp;&amp; dice &lt;= <span class="m">6</span>;{{< /api-code >}}
{{< /api-section >}}
{{< /api-item >}}
{{< api-item id="random_float" name="random_float" >}}
{{< api-code >}}<span class="k">proc</span> <span class="nf">random_float</span>(min: float, to end: float): float{{< /api-code >}}
{{< api-text >}}
A random number.
{{< /api-text >}}
{{< api-section >}}{{< api-title >}}Parameters{{< /api-title >}}
{{< api-row >}}{{< api-name >}}<code>min</code>{{< /api-name >}}
{{< api-text >}}
the smallest value
{{< /api-text >}}
{{< /api-row >}}
{{< api-row >}}{{< api-name >}}<code>to:</code> (<code>end</code>){{< /api-name >}}
{{< api-text >}}
the value isn't included, so this has to be larger than min
{{< /api-text >}}
{{< /api-row >}}
{{< /api-section >}}
{{< api-section >}}{{< api-title >}}Example{{< /api-title >}}
{{< api-code >}}<span class="k">let</span> part = <a href="#random_float">random_float</a>(<span class="m">0.0</span>, to: <span class="m">1.0</span>);
<span class="k">#assert</span> part &gt;= <span class="m">0.0</span> &amp;&amp; part &lt; <span class="m">1.0</span>;{{< /api-code >}}
{{< /api-section >}}
{{< /api-item >}}
{{< api-item id="random_ints" name="random_ints" >}}
{{< api-code >}}<span class="k">proc</span> <span class="nf">random_ints</span>(count: int, <span class="k">from</span> min: int, to end: int): <a href="{{< relref "array.md" >}}#array-1">Array</a>&lt;int&gt;{{< /api-code >}}
{{< api-text >}}
Several random whole numbers, the same value can be there more than once.
{{< /api-text >}}
{{< api-section >}}{{< api-title >}}Parameters{{< /api-title >}}
{{< api-row >}}{{< api-name >}}<code>count</code>{{< /api-name >}}
{{< api-text >}}
how many values
{{< /api-text >}}
{{< /api-row >}}
{{< api-row >}}{{< api-name >}}<code>from:</code> (<code>min</code>){{< /api-name >}}
{{< api-text >}}
the smallest value
{{< /api-text >}}
{{< /api-row >}}
{{< api-row >}}{{< api-name >}}<code>to:</code> (<code>end</code>){{< /api-name >}}
{{< api-text >}}
the value isn't included
{{< /api-text >}}
{{< /api-row >}}
{{< /api-section >}}
{{< api-section >}}{{< api-title >}}See also{{< /api-title >}}
{{< api-row >}}{{< api-name >}}<a href="#random_int"><code>random_int</code></a>{{< /api-name >}}
{{< /api-row >}}
{{< /api-section >}}
{{< api-section >}}{{< api-title >}}Example{{< /api-title >}}
{{< api-code >}}<a href="#set_seed">set_seed</a>(<span class="m">3</span>);
<span class="k">let</span> first = <a href="#random_ints">random_ints</a>(<span class="m">5</span>, <span class="k">from</span>: -<span class="m">10</span>, to: <span class="m">10</span>);
<a href="#set_seed">set_seed</a>(<span class="m">3</span>);
<span class="k">let</span> second = <a href="#random_ints">random_ints</a>(<span class="m">5</span>, <span class="k">from</span>: -<span class="m">10</span>, to: <span class="m">10</span>);
<span class="k">#assert</span> first.size() == <span class="m">5</span>;
<span class="k">#assert</span> first[<span class="m">4</span>] == second[<span class="m">4</span>];{{< /api-code >}}
{{< /api-section >}}
{{< /api-item >}}
{{< api-item id="random_floats" name="random_floats" >}}
{{< api-code >}}<span class="k">proc</span> <span class="nf">random_floats</span>(count: int, <span class="k">from</span> min: float, to end: float): <a href="{{< relref "array.md" >}}#array-1">Array</a>&lt;float&gt;{{< /api-code >}}
{{< api-text >}}
Several random numbers.
{{< /api-text >}}
{{< api-section >}}{{< api-title >}}Parameters{{< /api-title >}}
{{< api-row >}}{{< api-name >}}<code>count</code>{{< /api-name >}}
{{< api-text >}}
how many values
{{< /api-text >}}
{{< /api-row >}}
{{< api-row >}}{{< api-name >}}<code>from:</code> (<code>min</code>){{< /api-name >}}
{{< api-text >}}
the smallest value
{{< /api-text >}}
{{< /api-row >}}
{{< api-row >}}{{< api-name >}}<code>to:</code> (<code>end</code>){{< /api-name >}}
{{< api-text >}}
the value isn't included
{{< /api-text >}}
{{< /api-row >}}
{{< /api-section >}}
{{< api-section >}}{{< api-title >}}See also{{< /api-title >}}
{{< api-row >}}{{< api-name >}}<a href="#random_float"><code>random_float</code></a>{{< /api-name >}}
{{< /api-row >}}
{{< /api-section >}}
{{< /api-item >}}
