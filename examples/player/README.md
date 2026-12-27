# Player

The first screen of AffrescoUI on a phone or a tablet: the apps it opens on the device alone, each with a sheet that
deletes what it keeps, and joining an app that runs on the person's computer. It is a screen document like the other
examples, in JSON and in Lisp, shown by the program in [`apps/mobile`](../../apps/mobile/README.md).

```sh
./build/affrescoui test examples/player/lisp/index.scenarios.json
```

- **The apps** are the examples of `apps.json` (`apps.lisp`), each a card a thumb opens. On a phone those with a layout
  for one (`fits`) come first; on a tablet they are all together, in columns. Forge isn't among them: it works on
  folders and programs, which a phone doesn't give.
- **Joining** says what to press on the computer, then offers the camera where the program has one, a pasted link, and
  the computer joined before.
- **The edges** a device covers (`window.safeArea`) stay clear, and it follows the system's light or dark scheme and
  its language: English, Spanish or French.

What it asks of the program, by `call`; each but `player.view` is taken only from the person's own press. Every one but
`player.open` answers with the view:

| Native | Does |
|---|---|
| `player.view` | The view: `scan` (a camera can read a code), `kept` (the ids of the apps that keep data), `again` (the app of the computer it can connect to again, or empty), `joining` (`idle`, `connecting`, `expired`, `notFound`, `lost`, `failed`, `notALink`, `cameraOff`, `unavailable`) and `detail` |
| `player.open` | Opens the app `id` of `state.apps` in this screen's place |
| `player.deleteData` | Deletes what the app `id` keeps on the device |
| `player.scan`, `player.paste` | Joins with the code the camera reads, or with the link on the clipboard |
| `player.again`, `player.forget` | Connects to the computer joined before, or forgets it |
| `player.stop` | Ends a connection under way |

The program pushes the view with the action `player.show` (`{view, page?}`) and a note with `player.note` (`{key, name,
why}`). A code's link is a secret: the program reads it and never gives it to the document.
