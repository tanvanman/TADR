# The developer's settings: `local.json`

What differs from one developer's machine to the next lives in `local.json`, beside `SKILL.md`.
It is **never committed** (`.gitignore`): it names folders on one machine. Every key is optional;
a key the tool does not know is ignored; a file that is not a JSON object stops the tool by name.

**A checkout ships without it, and the agent creates it** the first time a key is needed — a
`tadr-cli` refusal names the file and the key — writing only the keys it has values for. When the
file exists, add or change a key and keep the rest. A value the agent cannot find on the machine
(where the user plays a mod from, where their DirectPlay files are) comes from the user, and so
does a choice that is theirs (`firewall`).

```json
{
  "directplay": "/path/to/a/folder/of/Microsoft's/DirectPlay/files",
  "firewall": true,
  "games": {
    "prota": "/path/to/the/folder/you/play/ProTA/from",
    "ota": "/path/to/the/folder/you/play/TADR/from"
  }
}
```

| key | what it is | used by |
|---|---|---|
| `directplay` | the folder holding Microsoft's eight DirectPlay files (Linux only: Wine's own cannot host a network game, and the files are not shipped here — `references/multiplayer.md`) | `tadr-cli mp start` on Linux |
| `firewall` | the user's answer, asked once before the first network game on Windows: `true` for a Windows Firewall rule per instance, `false` to let Windows ask about each new instance (`references/multiplayer.md`, *Windows Firewall*) | `tadr-cli mp start` on Windows, which refuses until it is set |
| `games` | the folder you play each mod from, keyed by the mod's name as `--mod` takes it (`ota`, `bta`, `prota`, `mayhem`, `escalation`, `tazero`, `twilight`) | `tadr-cli create` without `--game`: the entry for `--mod`, or the only entry when there is one |

A path may start with `~`. On Windows write backslashes doubled (`"C:\\Games\\ProTA"`) or use
forward slashes.
