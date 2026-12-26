# Slides
> Read before you make or change a deck, or any 16:9 artboard that will be presented.

## Before the first slide
Write the deck as a list of sentences, one per slide, each saying what the listener should believe after it. Read only those sentences: if they do not tell the story, more design will not help. Put the list in the chat with the brief, or `draw` it on the board for a long deck.

## Files
- One file per slide at 1920x1080, numbered so that the names sort: `01-cover.html`, `02-problem.html`. That order is the order of the PDF.
- One `tokens.css`, and one `slide.css` with the frame that all slides share: margins, title position, page number.
- To add one between two others, use `02b-…`. Do not rename the whole deck: cards, notes and claims belong to files.

## On a slide
- One idea. If the title needs an "and", make two slides.
- The title is the message ("Churn halved after onboarding calls"), not the topic ("Churn").
- Leave 96 px or more at the sides, and 80 px at the top and bottom.
- Reading text 28 px or larger, nothing below 20 px. If it does not fit, cut words, not size.
- Titles stand in the same place on every slide, to the pixel. Compare them: `artboard_inspect` with the title's selector on two cards gives the same `rect`.
- Change the kind of slide. After two with text, use one number, one picture or one sentence on the whole area. Cover, section and closing slides may break the grid.
- At most five points in a list, one line each. Better: no list.
- Numbers name their source, small, at the bottom.
- Notes for the speaker do not belong on the slide. Put them in the chat or in a separate file.

## Look at the deck as a whole
After each slide run the review. When the set is done, look at every slide once more at `scale: 0.25`, in order. Ask: does the eye land on the message first, do two neighbours look the same, does one slide belong to another deck?

`export_pdf` without `cardIds` takes every artboard on the board, also variants and trials. Pass the ones you want, in order. More in `pdf`.
