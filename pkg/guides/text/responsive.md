# Responsive
> Read before you make one page for several screen sizes.

## One file, several cards
Write one page with real media or container queries, and show it several times:

`show {"items": [{"path": "landing.html", "sizes": ["phone", "tablet", "desktop"]}]}`

Every card draws the same file at its own width, so media queries apply, and one save repaints all of them. This is the default. Write separate files only if the screens really have different content.

- In the page, `canvas-viewport` is the size of its first card and of `napkin shot`. The other cards have their own.
- Use no fixed `width` on `body` or the main element. Use `max-width` and let it shrink.
- Prefer container queries for parts that appear in several places.

## What has to change
Smaller is not the same page with less room. Per part, decide:

| | Wide | Narrow |
|---|---|---|
| Columns | side by side | stacked, the important one first |
| Headline | large | smaller: `clamp()`, and check both ends |
| Table | rows and columns | the two columns that matter, or one block per row |
| Menu | links in a row | a button, or the three that matter |
| Picture | wide crop | another crop: `object-position`, or `<picture>` |
| Side margin | 64 to 120 px | 16 to 24 px |

Cut words for the narrow one, too.

## Check every size
A page is done when all its cards are:

1. `artboard_shot` of each card. Page height differs: set each card's `viewport` with `card_update` so that the whole page is visible.
2. `overflows` is empty on each. On the narrow one, an entry with the edge `right` is the usual fault: something has a fixed width, or a long word does not break.
3. At a width between two sizes, for example `card_update` to 600, nothing collapses. Set it back afterwards.
4. Things to tap are 44 px high on the narrow card.

`export_pdf` without `cardIds` would print every size. Name the ones you want.
