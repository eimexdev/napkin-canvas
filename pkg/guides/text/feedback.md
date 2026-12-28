# Feedback
> Read when the person points at something, leaves notes or marks on the board, or asks you to stay and listen.

## What "this" is
Call `selection_get` when a message says "this", "here" or "that heading". It returns the card and, if the person is inside an artboard, the element with its selector, file and line. `shot: true` adds a picture. They may have clicked elsewhere since: if the selection does not fit the message, ask, and name what you see selected.

A code (1B) is a card and a name ("in Intro") is an area. Both are in `board_get`.

## Notes
The person writes `@agent` or `@YourName` in a note. Pinned to an element, it carries `pin` with the selector, file and line: change exactly that element.

1. `mentions` when you start and when you finish. The board cannot call you.
2. `agent_claim` the card, so that the person sees that it is being done.
3. Read what the note is attached to, and look at the card before you change it.
4. Change it, and look again.
5. `mention_done` if the change is the answer. `mention_reply` if there is something to say: a question, a reason against it, two options. Say it in the chat, too.
6. Release the claim.

To stay available, call `mention_wait`, again and again. When it returns `timedOut: true`, nothing happened: call it again. Stop when the person says so.

## Marks
Drawings, shapes and sticky notes that lie on a slide are cards of their own. `artboard_shot` does not show them, so read them from `board_get`. To find what a mark is on, convert its place into the page: `x = (mark.x - card.x) * viewport width / card.w`, and the same for y. Then ask `artboard_inspect` with `x` and `y`.

A circle means "look at this", an arrow "move it there", a line through something "remove it". If a mark can mean two things, ask.

## Doing what was meant
- "Make it pop", "cleaner", "more serious" are about an effect. Say in one sentence what you will change to get it, then do it: "Fewer greys, and the number twice as large."
- Do the small request as a small change. Do not improve the rest while you are there; mention it instead.
- If a request makes something worse, such as text nobody can read, do it if they insist, and say once what it costs.
- If the person has edited the page by hand, that is an answer about taste. Keep it, and follow it on the other pages.
- To offer a choice, use `artboard_duplicate` and change the copy, so that both can be seen. Two or three, clearly different.
- When the same remark comes twice, it is about the system: change the token or the shared class, and tell them.
