---
title: 'array'
summary: 'A list of values that can change size.'
---

A list of values that can change size.

{{< api-section >}}{{< api-title >}}Example{{< /api-title >}}
{{< api-code >}}<span class="k">var</span> values = <a href="#array-1">Array</a> [<span class="m">1</span>, <span class="m">2</span>];
values.add(<span class="m">3</span>);
values[<span class="m">0</span>] = <span class="m">4</span>;
<span class="k">#assert</span> values.size() == <span class="m">3</span>;
<span class="k">#assert</span> values[<span class="m">0</span>] == <span class="m">4</span>;{{< /api-code >}}
{{< /api-section >}}
{{< api-list title="Types" >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">struct</span> <span class="k">#array</span> <a class="nf" href="#array-1">Array</a>&lt;T&gt;{{< /api-code >}}
{{< api-text >}}
Use `array[index]` to get and set the values.
{{< /api-text >}}
{{< /api-entry >}}
{{< /api-list >}}

## Types in detail

{{< api-item id="array-1" name="Array" >}}
{{< api-code >}}<span class="k">struct</span> <span class="k">#array</span> <span class="nf">Array</span>&lt;T&gt;{{< /api-code >}}
{{< api-text >}}
Use `array[index]` to get and set the values. If the values own something then `set`, `remove` and `clear` can't be used,
since the values would be lost.
{{< /api-text >}}
{{< api-section >}}{{< api-title >}}Parameters{{< /api-title >}}
{{< api-row >}}{{< api-name >}}<code>T</code>{{< /api-name >}}
{{< api-text >}}
the type of the values
{{< /api-text >}}
{{< /api-row >}}
{{< /api-section >}}
{{< api-item id="arraysize" name="Array.size" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">size</span>(): int{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="arrayhas" name="Array.has" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">has</span>(index: int): bool{{< /api-code >}}
{{< api-text >}}
Is there a value at the index? The first index is 0.
{{< /api-text >}}
{{< /api-item >}}
{{< api-item id="arrayget" name="Array.get" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">get</span>(index: int): T{{< /api-code >}}
{{< api-text >}}
The same as array[index], but that also shows where it was used if there is no such index.
{{< /api-text >}}
{{< /api-item >}}
{{< api-item id="arrayset" name="Array.set" >}}
{{< api-code >}}<span class="k">proc</span> <span class="k">mut</span> <span class="nf">set</span>(index: int, move value: T){{< /api-code >}}
{{< /api-item >}}
{{< api-item id="arrayadd" name="Array.add" >}}
{{< api-code >}}<span class="k">proc</span> <span class="k">mut</span> <span class="nf">add</span>(move value: T){{< /api-code >}}
{{< api-text >}}
Add a value to the end.
{{< /api-text >}}
{{< /api-item >}}
{{< api-item id="arraytake" name="Array.take" >}}
{{< api-code >}}<span class="k">proc</span> <span class="k">mut</span> <span class="nf">take</span>(index: int): T{{< /api-code >}}
{{< api-text >}}
Remove a value and return it. What is after it is moved one step.
{{< /api-text >}}
{{< api-section >}}{{< api-title >}}Example{{< /api-title >}}
{{< api-code >}}<span class="k">var</span> values = <a href="#array-1">Array</a> [<span class="s">&#34;a&#34;</span>, <span class="s">&#34;b&#34;</span>];
<span class="k">#assert</span> values.take(<span class="m">0</span>) == <span class="s">&#34;a&#34;</span>;
<span class="k">#assert</span> values[<span class="m">0</span>] == <span class="s">&#34;b&#34;</span>;{{< /api-code >}}
{{< /api-section >}}
{{< /api-item >}}
{{< api-item id="arrayreplace" name="Array.replace" >}}
{{< api-code >}}<span class="k">proc</span> <span class="k">mut</span> <span class="nf">replace</span>(index: int, move value: T): T{{< /api-code >}}
{{< api-text >}}
Change a value and return the old one.
{{< /api-text >}}
{{< /api-item >}}
{{< api-item id="arrayremove" name="Array.remove" >}}
{{< api-code >}}<span class="k">proc</span> <span class="k">mut</span> <span class="nf">remove</span>(index: int){{< /api-code >}}
{{< api-text >}}
Does nothing if there is no such index.
{{< /api-text >}}
{{< /api-item >}}
{{< api-item id="arrayclear" name="Array.clear" >}}
{{< api-code >}}<span class="k">proc</span> <span class="k">mut</span> <span class="nf">clear</span>(){{< /api-code >}}
{{< /api-item >}}
{{< /api-item >}}
