# Tokens and shared parts
> Read before you change a colour, size or part that more than one artboard uses, and when you start a set.

## One place for each decision
Shared values are CSS custom properties in one file that every artboard links. A save repaints every card that uses it.

```css
:root {
  /* raw values */
  --blue-600: #1f5fbf;
  /* what they are for */
  --ground: #ffffff;
  --text: #16181d;
  --text-quiet: #5a6070;
  --line: #dfe2e8;
  --action: var(--blue-600);
  --space-1: 4px; --space-2: 8px; --space-3: 16px; --space-4: 32px;
  --radius-control: 8px;
  --font-body: "Public Sans", sans-serif;
  --size-body: 17px;
}
```

- Name by job, not by look: `--action`, not `--blue`. Pages use the job names only.
- Few. A value that is used once does not need a name.
- Use a lighter version of a colour with `color-mix(in oklab, var(--action) 15%, transparent)` instead of a new token.
- If the folder has tokens, use them, also when you would have named them otherwise. Read the file again before you change it.
- A second theme is a second block that sets the same names. `prefers-color-scheme: dark` never applies here, so switch with a class or an attribute.

## Change it at the right level
Before you edit, ask what the request is about:

1. **A value everywhere** ("the blue is too loud"): the token.
2. **A part wherever it appears** ("buttons should be rounder"): the class in the shared style sheet.
3. **This one thing, in a way others may need**: a modifier class, such as `.button.is-quiet`.
4. **This one place only**: an inline style, with `artboard_patch`. Say in your summary that it is an exception.

Do not work around level 1 or 2 with ten exceptions. And do not remove an exception that was there before: somebody wanted it.

## Before you change something shared
- Search the folder for the name, and count the cards it touches. If that is more than the person has in mind, tell them.
- An equal number is not the same decision. `16px` can be a margin in one place and a text size in another. Replace a raw value with a token only where the purpose is the same.
- To rename or split: add the new one, move every use, look at the cards, then remove the old one.
- Afterwards look at each card that uses it, not only the one you were working on.

## Parts that repeat
There are no components. These do the job:

| Part | How | Good to know |
|---|---|---|
| Button, badge, card | a class in the shared style sheet | markup is repeated, looks are not |
| Icon, logo | one `icons.svg` with `<symbol>`s, used as `<svg><use href="./icons.svg#check"/></svg>` | takes `currentColor` |
| Block that is the same everywhere, such as a footer | a page in a hidden folder, shown with `<iframe src="./.parts/footer.html">` | the dot keeps it from becoming a card; it is fixed in size, cannot vary, and inspect stops at the frame |

To turn copies into a shared part: find all of them, replace one, compare its card before and after, then do the rest. Say which copies are left.
