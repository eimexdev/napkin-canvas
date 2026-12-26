# Images
> Read before you put a photo, an illustration or a logo into a page, or generate one.

## Where they come from
1. What the person gave you. Pictures they paste or drop on the board are in `images/` in the board's folder; `board_get` names the file of each image card.
2. A drawing that you write yourself as inline SVG: icons, diagrams, patterns, simple scenes.
3. A generated or licensed picture, with your own tools. Napkin Canvas has none. Generating often costs the person money, so do it when they asked for it, or ask first.

Until there is a real picture, put a plain area with the right proportions and one quiet tone in its place, and say that it is a placeholder. Do not fill it with a gradient that pretends to be a photo. Never draw somebody's logo from memory.

## Files
- Save them in the board's folder and link them with a relative path. Remote addresses are refused and appear in `netFailures`.
- PNG, JPEG, WebP, GIF, BMP and SVG are drawn in pages. AVIF, HEIC and TIFF are not: convert them, also when the card on the board shows them.
- Export at twice the size at which it is shown, and not more. A photo 600 px wide needs 1200 px.
- A logo, an icon or line art is SVG. A photo is JPEG or WebP. A screenshot is PNG.
- Give every file a name that says what it shows, and every `<img>` an `alt`.

## In the page
- Set the box with `width` and `aspect-ratio`, and the crop with `object-fit: cover` and `object-position`. Look at the crop: faces and products are cut off easily.
- Text on a photo needs a calm area or a dark layer behind it. Check the contrast at the brightest spot under the letters, not at the average.
- Pictures in a set belong together: one kind of light, one distance, one treatment. One picture that is really good beats four that are fine.
- Look at the picture itself before you use it, not only at the page. Generated ones need a look at hands, text and repeated patterns.
