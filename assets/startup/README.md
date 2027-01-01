# WOTW-NX CRT startup

Adapted from the HTML supplied by the project owner. Original file SHA-256:
`a0d51da315a5c48827392617d4a3b835858535ecc894e1399162c5459f2313a0`.
The supplied file initially selected PES18-NX; this copy selects WOTW-NX and
uses Tom and Jerry: War of the Whiskers and generic rights-holder wording.
The scrubber labels and export filename now match the actual eight-second timeline.

The owner approved the complete eight-second sequence, superseding the earlier
three-second static legal-screen requirement:

- 0.00–0.55: CRT power-on.
- 0.55–2.05: “This port is brought to you by”.
- 2.05–2.40: Channel change.
- 2.40–4.00: JohnJames29 credit.
- 4.00–4.35: Channel change.
- 4.35–8.00: WOTW-NX legal notice.

The native port plays the actual authored canvas pixels at 30 frames per second.
It does not embed a browser. Sound is off, matching the supplied HTML default.
The canvas remains 1280×720 with its original 4:3 tube and bezel, scaled as one
16:9 frame. Before the intro clock starts, the first in-game LOAD_ENB/LENB image is decoded
from the user’s own game files. After eight seconds it is uploaded once as an
unmodified static cover for remaining initialization. No fake progress, port bar
animation, replay or extra timer is added. The original game takes over on its
first draw. The cover cannot reactivate during later loading. If the optional
cover image is unavailable, the last CRT frame remains as a logged fallback.
Completed initialization steps remain available in diagnostics only.
No original game artwork is present in this folder.

`startup.bin` contains 240 bounded lossless QOI delta frames. It is compiled into
the NRO; no new external installation file is required. The pack is about 40 MiB.
Playback uses one reusable GPU texture and temporary CPU pixel buffers, released
before guest startup. It changes neither gameplay rendering nor controllers.
Late frames are caught up using elapsed time, rather than extending the intro.
The log records duration, decoded/presented/skipped frames and upload failures.
Actual Switch presentation smoothness remains unverified.

Normal source builds need only the committed pack and the existing SDK. To edit
the design and regenerate the pack, install Node, Playwright with Chrome, Python
and Pillow, then run from the source root:

```sh
node tools/export_startup.mjs .build-temp/startup-frames
python tools/build_startup.py --frames .build-temp/startup-frames
```

`PLAYWRIGHT_MODULE` can name an existing Playwright module; `CHROME_CHANNEL`
defaults to `chrome`. These are authoring dependencies, not runtime dependencies.
`startup.json` records per-frame hashes and the authored HTML hash. The native
decoder is also exercised by `tests/startup_sequence_test.cpp` on PC.
