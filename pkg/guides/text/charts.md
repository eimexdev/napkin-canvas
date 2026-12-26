# Charts
> Read before you draw a chart, a graph, a map or any figure that shows data.

No script runs in an artboard, so no chart library does either. Write the chart as SVG. Calculate the coordinates in Python, Node or whatever you have, and paste the result inline, or save it as a local `.svg`. Do not place points by eye.

## Choose
Say in one sentence what the chart shows. That sentence is its title.

| The point is | Use |
|---|---|
| one number | the number, large, with what it is compared to |
| a comparison | horizontal bars, sorted |
| a change over time | a line; bars for few periods |
| a share of a whole | one stacked bar; a ring for two or three parts at most |
| a relation | dots |
| exact values | a table |

## Draw
- Bars start at zero. A line may start elsewhere, and then the axis says so.
- Charts that stand side by side have the same scale.
- Write the label at the line or bar, in its colour or next to it. Then no legend is needed.
- One colour for what the title is about, grey for the rest. Never more than five colours. Colours that mean order go from light to dark in one hue.
- Few, faint grid lines, round numbers on the axis, the unit once.
- Labels are text in the SVG, not smaller than the smallest size in `typography`. If the SVG is scaled down, so is the text: draw it at the size at which it is shown.
- Put class names on series and labels, so that a single one can be found and patched.

## Check
1. Keep the data and the script beside the page, in a folder such as `data/`. The next change needs them.
2. Take three points, the largest, the smallest and one in the middle, and work out from their coordinates which value they show. Compare with the data. `artboard_inspect` gives the `rect` of a bar.
3. Parts of a whole add up to 100.
4. Look at a crop with `selector` at `scale: 2`: labels must not touch each other or the line.
5. Name the source and the date. Invented data is marked as an example.
