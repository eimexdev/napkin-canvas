# PDF
> Read before you export a PDF, or design something that will be printed or sent as one.

## Export
- `export_pdf` with `cardIds` in the order of the pages. Without them it takes every artboard on the board, trials and other sizes included.
- Each page has the size of its artboard. Mixed sizes give mixed pages.
- `out` names the file. Otherwise it goes to an export folder inside `.canvas-data`, where nobody finds it.
- The answer has `pages` and `bytes`. Compare the number of pages with what you expected.

Run the review on each page first. A font that is missing on the board is missing in the PDF.

| `compression` | For |
|---|---|
| `original` | the default |
| `lossless` | printing, archives, screenshots that must stay exact |
| `share` | mail and chat: large photos are scaled down |

## What stays sharp
Text, shapes, gradients, SVG, masks and blend modes stay vectors, and text can be selected. Blurred shadows, `filter`, `backdrop-filter`, SVG noise and colour emoji become pictures at about 150 dpi. For print, use hard shadows, plain gradients and tints instead. If the file is unexpectedly large, look for a blur over the whole page.

Links to `http(s)`, `mailto` and `tel` can be clicked, so make addresses real links.

## For paper
- 2 px on the artboard are 1 pt on the page. So text of 10 pt is 20 px, and nothing should be below 14 px.
- Exact paper sizes are therefore 1190x1684 for A4 and 1224x1584 for Letter. The preset `a4` (1240x1754) has the right shape but comes out 4% larger: use it for reading on a screen, or print with "fit to page".
- `@page` and print styles are not used. Page breaks are up to you: one artboard, one page. When text runs on, end the page at a paragraph and make another file.
- Leave 60 px at every edge: printers do not reach further.
- Colours are RGB, and there are no crop marks. If a print shop asks for bleed or CMYK, say that this has to be done elsewhere.
- Large dark areas and pale grey text look worse on paper than on a screen.
