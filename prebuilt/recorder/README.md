# Prebuilt recorder, with encryption

These recorder DLLs are **not built from source in this repository**. They come from the same source as
[`src/Recorder416`](../../src/Recorder416/README.md), plus encryption that makes two kinds of cheating
harder:

- Game traffic between players is encrypted, so that a program watching the network can't read
  enemy positions from it.
- The recording on the player's own disk can't be read until the game ends.

That code is private because publishing it would help the people it is meant to stop. Nothing else differs
between the two builds when `VERSION` here and in `src/Recorder416/dist` is the same, and a release
isn't built unless it is.

## Which one to distribute

Every release zip holds both. The mod's maintainer chooses:

| in the zip | encryption | source |
|---|---|---|
| the recorder DLL beside `tdraw.dll` | yes | private |
| the one in `recorder-without-encryption` | no | public: `src/Recorder416`, which you can build and compare byte for byte |

Give every player of a mod the same one. The two can't be told apart by version number, but their
checksums differ, so VerCheck reports a difference between players who have different ones. Players
without encryption also weaken it for the others in their game.

To tell which one a DLL is, open Properties, Details in Explorer: the version of the build without
encryption ends in `-noenc`. Or compare its MD5 with the two `manifest.csv` files.
