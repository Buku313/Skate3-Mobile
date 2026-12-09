# Touch controls by u/antideodorant

Button artwork credited to [u/antideodorant on Reddit](https://www.reddit.com/user/antideodorant/).
Buku supplied these ten Reddit attachments for the touch-control update and
requested cleanup and vectorization on 2026-11-16.

The original attachments are preserved in `source/`. Editable transparent SVG
traces are in `vector/`; Android VectorDrawable resources are generated under
`android/app/src/main/res/drawable/touch_art_*.xml`.

Regenerate with `python3 artwork/touch/trace_buttons.py` (ImageMagick and Potrace).
The trace uses a fixed threshold, preserves the original lettering, and removes
the solid background. It does not invent or AI-redraw the artwork. Artist
attribution remains attached to all derivatives. No separate license statement
was included in the supplied attachments; no ownership of the original artwork
is claimed by this project.

The home icon is used for Start/pause with an explicit START label. The camera
icon maps to Back/Select. The two-hand icon presses LT and RT together; individual
trigger controls remain available. RB and stick/D-pad labels use the existing
drawn controls because no replacement artwork was supplied for them.

## Sources

- b: https://matrix.redditspace.com/_matrix/media/v3/download/reddit.com/c229m15828kh1
- back: https://matrix.redditspace.com/_matrix/media/v3/download/reddit.com/wyhc9oc828kh1
- x: https://matrix.redditspace.com/_matrix/media/v3/download/reddit.com/sesxjfj828kh1
- a: https://matrix.redditspace.com/_matrix/media/v3/download/reddit.com/6nv2vmr828kh1
- both_triggers: https://matrix.redditspace.com/_matrix/media/v3/download/reddit.com/6hn7e6y828kh1
- y: https://matrix.redditspace.com/_matrix/media/v3/download/reddit.com/bxhsgl5928kh1
- start: https://matrix.redditspace.com/_matrix/media/v3/download/reddit.com/owwn4xd928kh1
- lb: https://matrix.redditspace.com/_matrix/media/v3/download/reddit.com/hgubqhk928kh1
- rt: https://matrix.redditspace.com/_matrix/media/v3/download/reddit.com/bkm4wsr928kh1
- lt: https://matrix.redditspace.com/_matrix/media/v3/download/reddit.com/9tv0kay928kh1
