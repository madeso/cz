---
title: 'nullish'
summary: 'What a type needs to be used with `??` and `?.`.'
---

What a type needs to be used with `??` and `?.`.

{{< api-list title="Traits" >}}
{{< api-entry >}}
{{< api-code >}}<span class="k">trait</span> <a class="nf" href="#nullish-1">Nullish</a>{{< /api-code >}}
{{< api-text >}}
Something that could be missing.
{{< /api-text >}}
{{< /api-entry >}}
{{< /api-list >}}

## Traits in detail

{{< api-item id="nullish-1" name="Nullish" >}}
{{< api-code >}}<span class="k">trait</span> <span class="nf">Nullish</span>{{< /api-code >}}
{{< api-text >}}
Something that could be missing. Structs with this can be used with `value ?? other` and `value?.field`, and with
`value ??= other;` if there also is a `proc mut set(_:)`.
{{< /api-text >}}
{{< api-item id="nullishhas_value" name="Nullish.has_value" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">has_value</span>(): bool{{< /api-code >}}
{{< api-text >}}
Is there a value?
{{< /api-text >}}
{{< /api-item >}}
{{< api-item id="nullishget" name="Nullish.get" >}}
{{< api-code >}}<span class="k">func</span> <span class="nf">get</span>(): <span class="k">#auto</span>{{< /api-code >}}
{{< api-text >}}
Only called if there is a value. This could be the value or a pointer to it.
{{< /api-text >}}
{{< /api-item >}}
{{< /api-item >}}
