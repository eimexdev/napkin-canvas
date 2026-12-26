# Phone screen
> Read before you make or change an artboard about 390 wide.

Use `<meta name="canvas-viewport" content="390x844">`, or the preset `phone`. Design for one thumb and a glance.

## The frame
Paste the status bar below as the first element, and the home bar as the last. Both take their colour from the text around them, so they also work on a dark page. Leave them out only where an app hides them: a camera, a film, a game.

```html
<div class="status-bar" style="display:flex;justify-content:space-between;align-items:center;box-sizing:border-box;height:50px;padding:6px 26px 0 38px;font:600 16px/1 system-ui,sans-serif;flex-shrink:0">
  <span>9:30</span>
  <svg width="70" height="14" viewBox="0 0 70 14" fill="none" stroke="currentColor" aria-hidden="true">
    <path stroke-width="3" stroke-linecap="round" d="M2 11.5v0M7 11.5V9M12 11.5V6M17 11.5V2.5"/>
    <path stroke-width="1.8" stroke-linecap="round" d="M25.500 5.500a9 9 0 0 1 13 0M28.300 8.500a5 5 0 0 1 7.400 0"/>
    <circle cx="32" cy="11.500" r="1.500" fill="currentColor" stroke="none"/>
    <rect x="45.600" y="1.600" width="20" height="10.800" rx="3" stroke-width="1.200" opacity=".5"/>
    <rect x="47.600" y="3.600" width="13" height="6.800" rx="1.400" fill="currentColor" stroke="none"/>
    <path stroke-width="1.800" stroke-linecap="round" opacity=".5" d="M68.300 5.800v2.400"/>
  </svg>
</div>
```

```html
<div class="home-bar" style="width:136px;height:5px;margin:auto auto 8px;border-radius:3px;background:currentColor;flex-shrink:0"></div>
```

They need a parent that is a column: `body { margin: 0; min-height: 844px; display: flex; flex-direction: column }`. Everything between them goes in a `<main>` with `flex: 1`.

## On the screen
- Side margins of 16 to 24 px, the same on every screen of the set.
- What can be tapped is at least 44x44 px, with 8 px between two. The drawn icon may be smaller than its box. At the edge of the page, pull the box out by the difference, so that the icon itself stands on the margin.
- The main action sits in the lower third. One per screen.
- Body 16 or 17 px. Tab labels and captions not below 12.
- A tab bar has three to five entries, each with a word, and the current one differs in more than colour.
- Nothing important in the bottom 34 px: the home bar is there.
- Do not draw a phone around the screen, unless it is for an advertisement.

## Longer than the screen
Decide what the picture is for. To show what a person sees at first, keep 844 and let the last item be cut in the middle, so that it is clear the page goes on. Say so, since `overflows` will list it. To show all of it, make the page as tall as its content, in `canvas-viewport` and with `card_update`.

## A flow
One file per screen, numbered, in one named area, joined with `connect`. Show the states that people forget: empty, loading, an error, a very long name.
