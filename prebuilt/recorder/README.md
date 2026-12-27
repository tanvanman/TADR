# Prebuilt recorder, with encryption

These recorder DLLs are **not built from source in this repository**. They come from the same source as
[`src/Recorder416`](../../src/Recorder416/README.md), plus encryption that makes two kinds of cheating
harder:

- Game traffic between players is encrypted, so that a program watching the network can't read
  enemy positions from it. The TAF server also gets the key, because it needs to read the traffic to
  make the replay.
- The recording on the player's own disk is encrypted while the game runs, and decrypted when the game
  closes normally.

Both apply only to games played on TAF. Recordings of other games, such as LAN games, are never
encrypted.

That code is private because publishing it would help the people it is meant to stop. Nothing else differs
between the two builds when `VERSION` here and in `src/Recorder416/dist` is the same, and a release
isn't built unless it is.

## Recordings after a crash

If a TAF game crashes, its recording stays encrypted on disk. The TAF server holds the only key that can
unlock it, and gives it out like this:

1. In the TAF client, open the recording on the TADA page, by dropping the file on the address box.
   This starts a waiting period, and the client says when it ends.
2. Open it there again after that time. Once the game is over, the client decrypts the file in place
   and plays it.

The wait is there so that nobody can use this to read a game that is still being played.

The build without encryption never encrypts recordings.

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
