# Start
> Read once per session, before any other work on a board.

The design is a folder of ordinary `.html` files. Each file is a card on the board, drawn again whenever it is saved. A person is looking at that board while you work.

## Look first
1. `agent_join` with a note on what you will do.
2. `board_get`: cards with their codes, named areas, open mentions, who holds what, and `guides`, the guides that fit this board.
3. `selection_get`. "This" and "here" mean what is selected.
4. If there is work on the board already, look at one or two cards with `artboard_shot` at `scale: 0.5`, and read the style sheets they link. New work has to look like it belongs there.

## Something new
1. No style given? Read `brief`, write the brief and post it in the chat before the first file. If the folder has a `tokens.css` or a design system, use that and skip the brief.
2. Read the guide for the format: `slides`, `phone-screen` or `responsive`. For the craft: `typography`, `layout`, and when they come up `images` and `charts`.
3. Put colours, type and spacing in one `tokens.css` that every artboard links.
4. Write the page frame first and save it: head, size, background, the main regions. Then add one section per save. Every save has to be a complete page, because the person sees each one.
5. Look after every section (`review`). Fix what is wrong before you add more.
6. In a set, finish one artboard completely. It settles the style; the others follow it.

A page starts like this. The `canvas-viewport` line gives its size. Without it, that is the `width` and `height` in px of `html` or `body` in the CSS, else 1920x1080:

```html
<!doctype html>
<html lang="en">
<head>
  <meta charset="utf-8">
  <title>Pricing</title>
  <meta name="canvas-viewport" content="1440x900">
  <link rel="stylesheet" href="./tokens.css">
</head>
<body>…</body>
</html>
```

## A change to something that is there
- Read the file again first. The person can edit in the app, and that writes to the same file.
- One property or one text: `artboard_patch`. More than that: edit the file. Do not rewrite a page to change a part of it.
- Change a shared value where it is defined, not on every page (`tokens`).
- Leave alone what nobody asked about, and what the person set by hand.
- Nobody can undo what you write to a file. Before a bold change, make a copy with `artboard_duplicate` and change the copy.

## What surprises people
- Every `.html` file in the folder becomes a card, drafts and fragments too. Keep those outside the folder, or in one whose name begins with a dot.
- No script runs and nothing loads from the web. Use inline SVG, files in the folder, and `font_install`.
- The size belongs to the card once it exists. To make a page taller later, change `canvas-viewport` in the file and also call `card_update` with the new `viewport`.
- A card missing after a save: do not save again. Read `board_get` and say what you see.
- Long answers are cut and say so (`truncated`, `hint`). Ask again with a `selector`.

## Finish
Run `review`, release your claims, check `mentions`. Tell the person what changed, naming cards by code (1A) and never by id, whether you changed one page or a shared file, and what is still open.
