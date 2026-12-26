# Brief
> Read before a new design when nobody has given you a style.

Decide how it will look in words before you write a file, and post that in the chat. The person can correct five lines faster than five screens. Do not wait for an answer unless they asked to approve it.

## What to post
- **For whom, and to do what.** One sentence. "Shift leads checking cover on a phone, standing up" decides more than "a scheduling app".
- **Directions.** Three that could work, two or three words each. Cross out the first one that came to mind, unless the person named it: it is what everyone gets. Take the one of the others that fits the audience best, and say why.
- **Palette.** Four to six colours, each with its role and value: ground, text, quiet text, line, accent, and a second accent only if it has a job.
- **Type.** Families, the sizes you will use, and which weights.
- **The one idea.** What somebody will remember of this page: a huge number, a drawing, an odd crop, a single colour. One.

Then write the same values into `tokens.css`.

## Choosing colours
Think of a real place that belongs to the direction, and take every colour from something you could point at there. For a bakery's bookkeeping that could be till paper, pencil, the blue of a carbon copy, the red of a stamp. If you cannot say what a colour is taken from, it is filler: replace it.

- Decide how much of the page each colour covers. Mostly ground and text; the accent on a few things that matter.
- White and plain grey are good grounds for tools, documents and anything with a strong accent. A tinted ground is a statement, so it needs a reason in the direction.
- Give grey a tint only if the whole palette leans the same way.
- Do not say something with colour alone. Add a word, a shape or a position.
- Text against its ground needs a contrast of 4.5:1, or 3:1 from 24 px up. Calculate it from the two values while you choose. Quiet text usually fails first.

## What makes a design look generated
Avoid these unless the person asks for them:
- a cream page with a serif headline and a rust or terracotta accent
- a near-black page with one glowing accent, or a gradient from purple to blue
- three equal cards with an icon on top, and then three more
- a small line in capitals above every heading
- blurred blobs, glass panels and shadows on everything
- emoji where an icon belongs
- words that would fit any product: "Seamless", "Unlock", "Elevate"

The palettes in `recipes/` are there for their structure. Replace their colours with your own.

## Loud or quiet
A tool that people use all day should be clear, calm and dense enough. A poster, a launch page or a brand may be strange. Say in the brief which one this is. When the request is vague, make one thing and make it excellent, rather than several that are fine.

If you are asked for several directions, they must differ in layout, type and tone, not only in colour. Somebody should tell them apart at `scale: 0.2`.
