# Teammate cursors

Escalation builds include always-visible teammate cursor lights and names on
the battlefield and megamap. The megamap uses a smaller light and font. There is
no runtime switch or key to hold. Sharing positions requires compatible cursor
support at both ends. Players without it can continue playing normally.

Only active, mutually allied human peers participate. The local mouse is shared
while it is over the map and the game has focus. It is hidden over interface
panels, outside the window and when minimized. Disconnected, expired, spectator
and former-ally cursors are not drawn. Replays do not transmit or show live
cursor data. Returning to the menu or changing matches starts a fresh session.

The display draws a palette-blended light with an outlined name, without
changing selection, orders, line formations, extractor upgrades or grid building.
Normal and megamap projection use the same terrain coordinates as the native
pointer. It clips to the playable viewport and respects popup panels.

Received positions ease from the currently displayed position to the newest
sample over 70 milliseconds. There is no interpolation buffer or extrapolation
beyond that sample. First sightings, large jumps and expired positions snap
immediately; hidden cursors, alliance changes and new sessions clear the visual
state. Heartbeats at an unchanged position do not restart an unfinished ease.

Battlefield drawing uses the existing locked game buffer. Megamap drawing uses
its overlay pass before composition. A cursor-only megamap pass skips a busy
surface instead of waiting; other native overlays retain their normal locking.

## Build and wire format

`ALLIED_CURSORS_ENABLE` is explicitly 1 in the Escalation configuration and 0
in ProTA and the other five configurations. It has no INI option; modders choose
the feature in their `config_*.h` file.

Transport uses the existing CHAT05 extension router and a dedicated ID, 0x61.
The 65-byte subpacket has a NUL chat string and a zero final byte. Hello/HelloAck
negotiate a version and per-match session before any coordinates are sent.
Position updates are sent at most ten times per second per peer, only when
changed, plus one-second heartbeats. Discovery, replies and data share a global
90-packet/second budget. Duplicate or out-of-order updates are ignored; cursor
positions expire after two seconds without fresh data.

The fixed `->` guard and canonical uppercase hex fields are deliberate: the
legacy recorder copies some directed chat messages to enemy-chat subscribers.
This encoding cannot match that forwarding condition or recorder commands.
It requires no recorder DLL update and issues no unit orders or simulation changes.

Each subpacket is sent in a native 72-byte stored TA packet: a marker and
checksum, the unsequenced frame value `0xFFFFFFFF`, and the unchanged CHAT05
subpacket. Native XOR/checksum handling retains its historical final-three-byte
exclusion. The outer unsequenced frame does not consume or advance the game
packet sequence; cursor ordering remains in the inner cursor sequence field.

Sending uses the DirectPlay interface already owned by TA, including its recorder
proxy, with flags exactly zero for best-effort delivery. Cursor messages do not
join TA's sequenced outbound game-packet queue, request guaranteed delivery or
change its global guarantee setting. Failed sends are dropped without a reliable
fallback or a retained backlog of stale positions. The recorder's Send parser and
lock remain in the path, so this is not a nonblocking or strict-priority API.
A send taking over 25 milliseconds produces a diagnostic at most once per ten
seconds.

Startup checks all 77 native bytes of `HAPINET_sendpacket` in
`[0x004C97B0, 0x004C97FD)` before registering cursor handlers. A mismatch disables
the feature with a log message; no executable bytes are patched by this
transport. Named HAPINET/interface fields and the COM Send slot have layout
assertions. Nearby recorder inspection found its trace hook at `0x004C9740`
and the guarantee-setting function at `0x004C9790`, outside the checked range;
no DDraw or recorder splice overlaps that range.

Compatibility checks include the C++ `TPacket` CHAT05 length parser,
`PacketChatRouter`, the Pascal recorder's `packets/packet.pas` CHAT05 length
rule and `idplay.pas` chat-command/forwarding paths. The legacy
`packet_old.pas` and server `packet.pas` full-frame decoding and `SJCreateNew`
format were also checked. CHAT05 stays 65 bytes and its byte 64 stays NUL.
Existing packet meanings and the recording format are unchanged. Handlers only
queue acknowledgment state; actual sending happens later from the game-tick
callback. Players without cursor support continue playing normally; existing
wire-version-1 cursor builds can exchange positions with this build.

## Validation

Native Windows builds cover Escalation with cursors included and profiles with
the feature compiled out. Portable tests exercise the actual capture/render/controller
code with platform calls mocked, indexed-color blending and clipping, session
negotiation, pacing, lifecycle resets, and the legacy recorder routing rules.
Additional checks cover visual motion, the actual transport's authentication,
native signature failures, COM lifetime, failed sends, and the shared rendering
passes with busy-surface and match-transition cases:

- `test/allied_cursor_motion_test.cpp`
- `test/allied_cursor_transport_wire_test.cpp`
- `test/allied_cursor_transport_test.py`
- `test/allied_cursor_render_pass_test.py`

The wire tests compare a literal native packet fixture, the production encoder,
the existing C++ `TPacket` encoder/decoder and legacy recorder decoding rules.

Fresh in-game validation of the combined build remains necessary, especially
internet multiplayer with realistic unit counts. Automated checks do not
establish that cursor or unit lag has been eliminated.
