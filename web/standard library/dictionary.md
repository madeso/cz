---
title: 'dictionary'
summary: 'Find values with a key.'
---

Find values with a key.

{{< api-section >}}{{< api-title >}}Example{{< /api-title >}}
{{< api-code >}}<span class="k">var</span> ages = <a href="#dictionary-1">Dictionary</a> &#123;(<span class="s">&#34;a&#34;</span>: <span class="m">1</span>), (<span class="s">&#34;b&#34;</span>: <span class="m">2</span>)};
ages[<span class="s">&#34;c&#34;</span>] = <span class="m">3</span>;
<span class="k">#assert</span> ages.has(<span class="s">&#34;c&#34;</span>);
<span class="k">#assert</span> ages[<span class="s">&#34;a&#34;</span>] == <span class="m">1</span>;{{< /api-code >}}
{{< /api-section >}}
{{< api-list title="Types" >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">struct</span> <span class="k">#dictionary</span> <a class="nf" href="#dictionary-1">Dictionary</a>&lt;K, V&gt;{{< /api-code >}}
{{< api-text >}}
Use `dictionary[key]` to get and set the values.
{{< /api-text >}}
{{< /api-entry >}}
{{< /api-list >}}

## Types in detail

{{< api-item id="dictionary-1" name="Dictionary" >}}
{{< api-code >}}<span class="k">struct</span> <span class="k">#dictionary</span> <span class="nf">Dictionary</span>&lt;K, V&gt;{{< /api-code >}}
{{< api-text >}}
Use `dictionary[key]` to get and set the values. If the values own something then `set`, `remove` and `clear` can't be used,
since the values would be lost.
{{< /api-text >}}
{{< api-section >}}{{< api-title >}}Parameters{{< /api-title >}}
{{< api-row >}}{{< api-name >}}<code>K</code>{{< /api-name >}}
{{< api-text >}}
the type of the keys
{{< /api-text >}}
{{< /api-row >}}
{{< api-row >}}{{< api-name >}}<code>V</code>{{< /api-name >}}
{{< api-text >}}
the type of the values
{{< /api-text >}}
{{< /api-row >}}
{{< /api-section >}}
{{< api-item id="dictionarysize" name="Dictionary.size" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">size</span>(): int{{< /api-code >}}
{{< /api-item >}}
{{< api-item id="dictionaryhas" name="Dictionary.has" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">has</span>(key: K): bool{{< /api-code >}}
{{< api-text >}}
Is there a value for the key?
{{< /api-text >}}
{{< /api-item >}}
{{< api-item id="dictionaryget" name="Dictionary.get" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">get</span>(key: K): V{{< /api-code >}}
{{< api-text >}}
The same as dictionary[key], but that also shows where it was used if there is no such key.
{{< /api-text >}}
{{< /api-item >}}
{{< api-item id="dictionaryset" name="Dictionary.set" >}}
{{< api-code >}}<span class="k">proc</span> <span class="k">mut</span> <span class="nf">set</span>(key: K, move value: V){{< /api-code >}}
{{< api-text >}}
Adds the key if it doesn't exist.
{{< /api-text >}}
{{< /api-item >}}
{{< api-item id="dictionaryadd" name="Dictionary.add" >}}
{{< api-code >}}<span class="k">proc</span> <span class="k">mut</span> <span class="nf">add</span>(key: K, move value: V){{< /api-code >}}
{{< api-text >}}
Add a new key, it can't already exist.
{{< /api-text >}}
{{< /api-item >}}
{{< api-item id="dictionarytake" name="Dictionary.take" >}}
{{< api-code >}}<span class="k">proc</span> <span class="k">mut</span> <span class="nf">take</span>(key: K): V{{< /api-code >}}
{{< api-text >}}
Remove a key and return the value.
{{< /api-text >}}
{{< /api-item >}}
{{< api-item id="dictionaryreplace" name="Dictionary.replace" >}}
{{< api-code >}}<span class="k">proc</span> <span class="k">mut</span> <span class="nf">replace</span>(key: K, move value: V): V{{< /api-code >}}
{{< api-text >}}
Change a value and return the old one. The key has to exist.
{{< /api-text >}}
{{< /api-item >}}
{{< api-item id="dictionaryremove" name="Dictionary.remove" >}}
{{< api-code >}}<span class="k">proc</span> <span class="k">mut</span> <span class="nf">remove</span>(key: K){{< /api-code >}}
{{< api-text >}}
Does nothing if there is no such key.
{{< /api-text >}}
{{< /api-item >}}
{{< api-item id="dictionaryclear" name="Dictionary.clear" >}}
{{< api-code >}}<span class="k">proc</span> <span class="k">mut</span> <span class="nf">clear</span>(){{< /api-code >}}
{{< /api-item >}}
{{< api-item id="dictionarykeys" name="Dictionary.keys" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">keys</span>(): <a href="{{< relref "array.md" >}}#array-1">Array</a>&lt;K&gt;{{< /api-code >}}
{{< api-text >}}
All keys, sorted.
{{< /api-text >}}
{{< /api-item >}}
{{< api-item id="dictionaryadd_keys" name="Dictionary.add_keys" >}}
{{< api-code >}}<span class="k">proc</span> <span class="nf">add_keys</span>(<span class="k">mut</span> keys: <a href="{{< relref "array.md" >}}#array-1">Array</a>&lt;K&gt;){{< /api-code >}}
{{< /api-item >}}
{{< /api-item >}}
