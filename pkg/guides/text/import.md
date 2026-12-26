# Import
> Read before you bring in a design from Figma, a live page, a codebase or a screenshot.

The result has to be a page that needs nothing from outside: no script, no remote address, no build step. Put the original beside it: `show` a screenshot of it next to your card, and compare the two at the same scale.

## Take values, do not estimate them
Every colour, size and distance comes from the source: a tool that reads it, or its code. Only when there is just a picture do you measure, and then say that the numbers are approximate.

## From Figma
With a Figma MCP server or export:
1. Read the variables first and write them to `tokens.css` under their names. Keep the names: the person knows them. A value that the tool shows only as a name has to be looked up.
2. Read one frame at a time, with its sizes and auto layout. Auto layout becomes flex: direction, gap, padding, "fill" as `flex: 1`, "hug" as no fixed size.
3. Download every picture into the folder. Addresses on `localhost` that a Figma tool returns are refused here, like all others, and they stop working later.
4. Take vector art as SVG as it is. Do not redraw it.
5. Fonts: `fonts_list`, then `font_install`. If a font is commercial and missing, say so and name the substitute.
6. Layer names become class names, when they say something.

## From a live page
Save the page as it looks after its scripts have run, for example with a browser tool. Then remove `<script>`, copy the CSS and the pictures into the folder, and make every address relative. Remove what is not visible. Tracking code, cookie banners and personal data do not come along. Copy only what the person may use.

## From a codebase
- Link the project's real style sheet or token file, copied into the board's folder, so that the design uses the names the code uses. Note where it came from.
- Tailwind and Sass need their compiler: run it once on your pages and link the CSS that it writes. A script tag for Tailwind does nothing here.
- Render components to HTML with the project's own tools, and paste the result. Take the state that matters, not the empty one.

## Afterwards
`netFailures` has to be empty: it finds every address you missed. Search the files for `http`, `var(--` without a definition, and class names without a rule. Then compare with the original: width of the columns, line breaks in the headlines, weights. Tell the person what could not be brought over, such as animation, hover states or fonts.
