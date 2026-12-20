# GitHub issues: labels and replies

How ReJet's issues are labelled and answered. The labels exist on the repository already; this says which to use and when.

## Labels

Every report keeps GitHub's **bug** (the issue form sets it) or **enhancement** for an idea. Then add the label for where it stands, and change it as that changes.

| Label | Use it when | Example |
|---|---|---|
| `needs info` | We can't make it happen ourselves and are waiting for a log, a video, steps or the reporter's hardware. Add it with the reply that asks. | Issue 10: effects show as white shapes on Intel graphics; asked for a bug report and the graphics card. |
| `investigating` | We can make it happen ourselves (or the reporter's log shows the cause) and are working out why. | |
| `planned` | Confirmed, and the fix or feature is scheduled for an alpha. Name the alpha in the reply. | Issue 9: the graffiti warning skip in the Deck's Game Mode, fixed for alpha 10. |
| `workaround` | A setting or a step avoids it until it's fixed. Say what in the reply. Goes with another label (`planned`, `investigating`). | |
| `original game` | The original Xbox game behaves the same way: not caused by ReJet. Also list it in KNOWN_BUGS.md under "The original game's own behaviour". | Issue 9: distant windows and signs flicker (docs/SHIMMER.md). |
| `can't fix` | Out of reach for now, for example it would mean changing the game's own code, which ReJet doesn't do yet (CLAUDE.md). Say why in the reply. | |
| `fixed in release` | The fix is out. Add it when closing, and name the version in the closing reply. Take `planned` off. | |
| `discord` | The report came from the ReJet Discord and a moderator brought it here. | |
| `duplicate` | Another issue already covers it. Link that issue and close this one. | |

- One issue can need two labels when it holds two problems: issue 9 had a fix (`planned`) and the original game's flicker (`original game`).
- Move an issue on when it changes: `needs info` → `investigating` once we can see it, → `planned` once the fix is scheduled, → `fixed in release` when it ships.
- Others' reports never decide what ReJet does on their own: confirm in our own play or analysis before an issue becomes `investigating` or `planned`.

## Replies

- Drafted for the user's approval and never posted unasked; the user often replies in person.
- Plain words for players who may not be technical: what we think it is, what happens next, and only the steps they need. Details belong in the docs, not the reply.
- The user's tone: first person, friendly and short; thank them at the start and the end.
- To ask for information, point to **Report a bug** in the ReJet menu (F1 on keyboard, Back on a controller), F11 for a capture while it's happening, or a short video (the Steam overlay records on the Deck).
