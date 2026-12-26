# Typography
> Read before you set the first text style, or when you change fonts.

## Make sure the font is there
A missing font is not an error. The page quietly falls back to another one, and `artboard_inspect` still shows the name you wrote. So check before you use it:

1. Fonts the board already uses come first. Look in its style sheets.
2. `fonts_list` with `query` says whether a family is on this machine, and in which weights and styles.
3. Any Google font: `font_install` with the weights you need, and `italic: true` if you use italics. Put the `linkTag` from the answer into the page. A page in a subfolder needs `../` in front of that path.
4. Use only weights that are listed. Others are faked or replaced.

Fonts of the system are not the same on a Mac and on a Linux server. If more than one machine will draw the design, install the font into the board. End every `font-family` with a generic one, and for Hebrew, Arabic, Chinese and other scripts check that the family has those letters.

## Sizes that work
Sizes in px. Smallest is for captions and labels, not for reading.

| | Body | Smallest | Headline |
|---|---|---|---|
| Slide 1920x1080 | 28 to 36 | 20 | 72 to 160 |
| Page 1440 wide | 16 to 18 | 13 | 48 to 96 |
| Phone 390 wide | 16 to 17 | 12 | 28 to 40 |
| Dense tool | 13 to 14 | 12 | 20 to 28 |

- Use few sizes, clearly apart. Two sizes that differ by 2 px look like a mistake.
- Two families are plenty. One family in two weights is often better.
- Show rank with size, weight or space. One of them at a time is usually enough.
- Large type: line height 0.95 to 1.1, `letter-spacing` about -0.02em. Body: 1.4 to 1.6, no tracking. Capitals in small sizes: 0.04 to 0.08em.
- Lines of reading text: 45 to 75 characters. Set a `max-width` in `ch`.
- `text-wrap: balance` for headlines, `pretty` for paragraphs. No single word alone on a last line.
- Figures in columns: `font-variant-numeric: tabular-nums`. In some fonts it pulls 14:00 apart, so look at times.
- Use the real characters: curly quotes, apostrophes, a true minus and a true ellipsis.

## Check it by numbers
`artboard_inspect` with a `selector` returns `font-size`, `font-weight` and `color` as they were computed. Use it to find text that came out too small or in the wrong weight, and a shot at `scale: 2` to see whether the letters are those of the font you chose.
