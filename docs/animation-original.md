# How the original updates chores and animation each frame

A description, in our own words, of how Telltale Tool (the iPad build of Tales of Monkey Island)
plays chores and animates agents, written to find where the port does more work per frame than
the original. Worked out from the build's debug symbols and 480 decompiled functions of the chore,
playback, mixer, skeleton, idle / style and walking code (kept in `tmp/ios_anim/`, never in the
repository; index `tmp/ios_anim/INDEX.tsv`). 2026-12-13.

## Work done once, when a chore starts

- **Instances.** Playing a chore builds a chore instance: per agent of the chore an agent instance,
  and per resource of that agent a **playback controller** of its own (its priority is the
  resource's own priority, its contribution and time follow the resource's control keys, its
  parent is the chore's controller - see the mixer notes in RECON.md).
- **Registration.** Every animated value of every resource (a bone track, a property key, a
  texture value) is **registered once** with the target it animates: each agent has an
  *animation manager* with one entry per animated property, and each entry holds a ready
  **mixer** listing the values that feed it, kept sorted by priority. Bone tracks register with
  the skeleton instance the same way. Stopping the chore unregisters them.
- **Masks.** Each value's per-bone group weight (resource-group include x bone membership) is
  worked out at registration, not per frame.

## Work done every frame

- Each controller's clock advances (`PlaybackController::Advance`); a controller's contribution
  is its own times its parent's, cached when either changes.
- **Properties:** the frame's update walks every agent's animation manager; for each animated
  property it asks the mixer for the value, compares it with the property's current value, and
  writes it only when it changed (so callbacks fire only on change).
- **Skeletons** are posed lazily: when a visible mesh draws (see renderer-original.md).
- **Key lookup** is a binary search over the keys, with each key's interval kept as a
  precomputed reciprocal; no per-frame allocation.

## Where the port differs (the chores cost ~11 ms a frame on the Vita, run r13)

- The port walks every playing chore's tracks each frame, finds their agents by name and
  applies their keyed values (`chore_play.cpp`), instead of evaluating prepared per-agent,
  per-property mixers. Building such a per-agent list when a chore starts (and dropping it when
  it stops) would turn the per-frame work into "evaluate and compare" only.
- Mask weights and tracked bones are now cached per skeleton in the port's mixer (927f2d0),
  matching the original's once-only work there.
