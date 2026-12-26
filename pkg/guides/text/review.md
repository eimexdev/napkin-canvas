# Review
> Read before you call anything done, and use it after every section you add.

Look at each section when you have built it, not at the whole set at the end. A fault in the first artboard is repeated in all that follow.

## 1. What the program can tell you
`artboard_shot` returns the picture together with two lists. Deal with them first:

- `netFailures` has to be empty. Every entry is a font, picture or style sheet that is not in the picture you see.
- `overflows` has to be empty, or you can say why an entry is meant. `viewport`: it reaches past the page. `clipped`: a parent cuts it off. The px tell you how much.

Empty lists do not prove that nothing overlaps, that no label broke into two lines, or that the right font was used.

Three things are measured faster than seen, with `artboard_inspect` and a `selector`:
- **Same line.** Cells that should line up have the same `x`, or the same `x + w`.
- **Contrast.** Take `color` and the ground behind it, and calculate: 4.5:1, or 3:1 from 24 px up.
- **Size.** No `font-size` below the smallest for this format, no target on a phone under 44 px.

## 2. What you have to see
Look at the whole at `scale: 0.5`, then at the densest part with `selector` at `scale: 2`. Answer each of these:

- **First look.** Where does the eye land? Is that the most important thing?
- **Space.** Is anything cramped, or empty without a reason? Are equal things equally far apart?
- **Text.** Is there one clear order of rank? Bad line breaks, a lonely last word, text too long for its place?
- **Alignment.** Do the edges form a few clear lines?
- **Colour.** Does the accent mark what matters, and nothing else?
- **Sameness.** Is it one block repeated? Does it look like every other page of its kind?
- **Truth.** Do numbers add up, do names and dates make sense, is there leftover text?
- **Family.** Next to its neighbours on the board, is it part of the same set?

## 3. Say it, fix it, look again
Write one line: "1B: overflows clean, the price column was 6 px off, headline too close to the picture; fixing both." Naming nothing wrong at the first look usually means that you did not look.

Repair what you named, and nothing else. Do not throw a page away because part of it is wrong: the person has seen it and may like the rest. Then take another shot. After two rounds on the same fault, change the approach, not the numbers.

Done means: both lists are clear, every question above has an answer, and you have seen the picture of the final state, not of the one before the last edit.
