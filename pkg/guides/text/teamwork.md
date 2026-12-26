# Teamwork
> Read when other agents are on the board, or when you split work between several.

## Share out files, not sections
Two agents in one file overwrite each other. Give every artboard one owner. The shared style sheet has one owner, too: usually the one who made the first artboard.

1. `agent_join` under a name of your own, with a note on what you take. Pass the same `agent` on every call.
2. `agents_list` shows who is here and what they hold.
3. `agent_claim` the card before you open its file. An area can be claimed as a whole. If it is held, take other work. Do not wait for it, and do not edit it "just quickly".
4. A claim ends after 300 seconds. For longer work pass `ttlSeconds`, or claim again before it ends.
5. `agent_release` as soon as the card is done, and `agent_broadcast` one line: "1A done, taking 1C".

Claims are a promise, not a lock. Nothing stops a file from being written, so it works only if everyone keeps to it.

## Start together
The first artboard and `tokens.css` come from one agent. The others begin when both are there and have been looked at. Agents that start at the same moment from the same brief make three different designs.

What each one needs: the brief, the name of the style sheet, which files are theirs, and which finished card to match.

## While you work
- Need a new shared value? Ask its owner with `agent_broadcast` and name them. Do not add a second blue to your own page.
- After a change to a shared file, tell the others, and look at all cards it touches, also theirs.
- `events_wait` tells you when files, claims or the selection change. Pass `next` from the last answer as `since`, or you miss what happened between two calls.
- `artboard_patch` with `revision` is refused if somebody changed the file since you read it. Inspect again and look at what changed before you repeat it.
- An `@agent` note belongs to the first agent that takes it. Do not answer one that somebody else holds.

## Bring it together
One agent looks at the whole set at the end: titles in the same place, the same names for the same things, one tone. Compare numbers from `artboard_inspect` rather than impressions. Then all claims are released, and one summary goes to the person, not one from each agent.
