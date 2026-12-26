# Layout
> Read before you build a page with lists, tables, forms or many regions, and when something does not line up.

## Structure
- Flex and grid with `gap` for everything that belongs to the flow. Keep `position: absolute` for decoration and for things that really lie on top of others.
- Grid is the right tool for columns that must line up from row to row; `subgrid` works.
- Give parts a class that says what they are (`.plan-price`, not `.box3`). Patches, claims and the person's notes point at elements by selector, and a good name survives a rewrite.
- In a flex row everything shrinks, and a date or a label then wraps without anyone reporting it. Give what must stay whole `flex-shrink: 0` and `white-space: nowrap`.
- Do not fix heights around text. Let the content decide, and give the page the height it needs.
- `box-sizing: border-box` everywhere.

## Space
- Take every distance from one scale, for example 4, 8, 12, 16, 24, 32, 48, 64, 96.
- What belongs together is close; what does not is clearly apart. The gap inside a group is smaller than the gap around it.
- Space is a better divider than a line, and a line is better than a box. Put something in a card only if it can be picked up, moved or clicked as one thing.
- Keep one left edge that most things start from. Break it once, on purpose.
- Vary the rhythm. If every section has the same height and the same three columns, nothing is important.
- When you hesitate whether an element is needed, take it out and look.

## Rows
In a list, a table or a menu, the eye runs down the icons, the numbers and the buttons. They have to stand exactly below each other in every row, whatever the text before them does.

- Best is one grid for the whole list, with rows that use `subgrid`: then all rows share their columns.
- In rows made with flex, set a width on the icon, number and action cells and stop them from shrinking. Write the cell also where it has nothing in it.
- Numbers align right, text left. Give the text cell `min-width: 0`, or a long word pushes the rest away.
- Try the longest name and the largest number you can imagine.

Do not judge it by eye. `artboard_inspect` with `selector: ".row .amount"` returns the `rect` of every one: `x + w` has to be the same number for right-aligned cells, `x` for the others.

## Content
- Write what would really be there: plausible names, amounts that add up, dates in order, some long and some short. No "Lorem ipsum", "Item 1" or "John Doe".
- Show a state that happens. A dashboard where everything grows by 12% convinces nobody.
- Icons are inline SVG from one family, with one stroke width. Never emoji.
- A button says what it does: "Send invoice", not "Submit".

## Nothing cut off
`overflows` names every element that reaches past the page (`viewport`) or is cut by a parent (`clipped`), and by how many px. Fix the cause: less text, a smaller size, or a taller page (in the file and with `card_update`). `overflow: hidden` only hides the fault.
