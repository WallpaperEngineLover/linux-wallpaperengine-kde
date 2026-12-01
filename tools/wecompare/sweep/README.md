# Sweep of what WE ships

The library scenes only exercise what their authors used. This folder compares **everything the assets folder and the parsers
offer** with live WE, so a bug in an effect, shader, operator or key no installed scene uses is found here and not by a user.

- `inventory.py [--md file]` - effects, shaders, particle emitters / initializers / operators / renderers and scene.json keys that no
  probe names, with the number of installed library items using each. Run it after adding a probe.
- `effects_sweep.sh <out> <defaults|constants> <effects...>` / `effects_all.sh <out>` - one scene per effect in live WE and ours,
  ours scanned over time (`../phase_scan.py`), best whole frame difference per effect in `<out>/results.txt`. `defaults` = the effect's
  own constants (time driven effects move), `constants` = every constant a third of the way to the end of its range, speeds 0.
  Source textures of the effects are compiled to `.tex` like scenes ship them (live WE cannot load the assets' png files, nor
  the materials and shaders of a multi pass effect that are only in the assets folder).
- `particles_stats.py` - random emitters and initializers as distributions (Kolmogorov-Smirnov per measured value), because their
  draws never match pixel for pixel.
- `../probes/particle_ops.py [--set2]` + `render_series.sh` + `particles_fit.py` - deterministic operators, one particle per cell:
  ours at a 1/15 s step (the rig's WE runs 15 fps and integrates per frame) against WE's five frames, position fit per cell.

Rules of thumb found while building it: a whole frame difference of 0.3 or less at the best time is noise; WE's frames sit about 4 s
after the load and 1.1 s apart; a particle's random draws differ between engines, so only min == max settings compare; check the WE
frame for an "Assertion failed" dialog (a json value of the wrong type crashes WE's JsonCpp) before reading any number.
- `library_usage.py [--all]` - which of the names this README's lists still miss (object / scene keys, emitters, initializers, operators, renderers, child events, shaders) any installed item uses, reading every json of every package; `inventory.py` counts users through one text pattern per kind and undercounts.
- `library_keys.py [--examples]` - the other direction: json keys the installed items use that no engine source mentions, per context (project, scene general, object kinds, effects, particles, materials, models).
- `workshop_candidates.md` - workshop items found for the missing names, with what they turned out to cover.
