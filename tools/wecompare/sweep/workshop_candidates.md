# Workshop items to fetch for the sweep

Found 2026-11-18 from the Steam Workshop browse pages (titles and tag filters only). None of them is installed and none was checked for
the keys named here, so treat each entry as a lead: download, run `tools/wecompare/scan.py` and `sweep/inventory.py`, keep what hits.
Item pages answered HTTP 429 when read in bulk, so no descriptions were read.

The missing features come from the "Wallpapers needed from the workshop" list in TODO.md.

## 3D scenes with fog or volumetric light

For `fogdistance*`, `fogheight`, `fogheightcolor`, `fogheightstart` / `end`, `fogheightstartdensity` / `enddensity`, `volumetricsfront` /
`volumetricsback`. The workshop's "3D" tag combined with the search words fog, mist and volumetric gave only these.

- https://steamcommunity.com/sharedfiles/filedetails/?id=3379612251 (Foggy Graveyard)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3379618882 (Foggy Moonlit Graveyard)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3820296464 (Myers In Moonlit Autumn Street in the Mist)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3455731656 (Bendy and the Ink Machine : Chapter 4. Archives J-L)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3448754589 (Gordon Drift in Space Angle 3/3)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3447809766 (Gordon Drift in Space Angle 1/3)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3448750640 (Gordon Drift in Space Angle 2/3)

Most wallpapers with "fog" in the title are 2D art scenes and probably use no scene fog. Trending ones, if a second pass is wanted:

- https://steamcommunity.com/sharedfiles/filedetails/?id=3612458728 (Black & White Mountains Fog)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3027566885 (Foggy Valley - 4K)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3270478954 (Foggy Cybercity 01)

## Boids and flocking

For the particle operator `boids` and a flock with hundreds of particles. Types are unknown, some of these may be HTML web pages and not
scenes. No scene-tagged item has "boids" in its name; the scene-tagged hits are "flocking" ones.

- https://steamcommunity.com/sharedfiles/filedetails/?id=3327251654 (Lizard Boids)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3091523104 (simple boids)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3656291818 (BOIDS Simulator)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3682772849 (Deep Sea Flow // Interactive Swarm [4K 60FPS])
- https://steamcommunity.com/sharedfiles/filedetails/?id=3549195450 (Boids Clock)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3824994256 (Reynolds flocking, realtime)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3837848424 (boids)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3492132408 (coral kingdom lost ship flocking fishes, scene)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3272688662 (Birds of a Feather Flock Together, scene)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3272680364 (Birds of a Feather Flock Together, scene)

## Puppet warp with motion

For `rootmotion` and `skin`. Nothing is named after root motion, these are walking characters tagged Puppet Warp.

- https://steamcommunity.com/sharedfiles/filedetails/?id=3724880765 (Tom Tucker Walking Slowly)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2986727869 (Rain World - Slugcat family from intro walking)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3764437846 (Walking Dead-Clementine & AJ)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3605107156 (Night walk with Ozen. [Made in abyss])
- https://steamcommunity.com/sharedfiles/filedetails/?id=3371751955 (Shroom Walk)

## HDR and bloom

For the `bloomhdr*` general settings, a scene with `general.hdr` on, `camerafade`, `perspectiveoverride*`. These can also be probed with a
scene written by hand.

- https://steamcommunity.com/sharedfiles/filedetails/?id=2709087773 (Volcanic sakura (Bloom + HDR))
- https://steamcommunity.com/sharedfiles/filedetails/?id=2711209308 (Magic mountain (Bloom + HDR))
- https://steamcommunity.com/sharedfiles/filedetails/?id=2709937703 (Lonely Samurai (Bloom + HDR) W/ Music)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2505897870 (NITRO+ HDR(Bloom))
- https://steamcommunity.com/sharedfiles/filedetails/?id=3598497332 (Crimson Serenity | Red Moon Girl [4K / Parallax / Bloom])
- https://steamcommunity.com/sharedfiles/filedetails/?id=2734046775 (Space Mountains 1080p Bloom Ultra Post-Processing HDR)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3302253601 (Omega Squad Teemo +Bloom + Camera shake)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3841535398 (Space Simulation HDR)

## Audio reactive particles

For the audio processing panel: `supportsaudioprocessing`, `audioprocessing*` on emitters, operators and effects.

- https://steamcommunity.com/sharedfiles/filedetails/?id=2750419418 (Customizable Audio Particle System)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3723076581 (Pulse OLED | Audio reactive Particles)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2959358310 (Vibe - Audio Reactive Particles and Smoke + Digital Clock)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2867587522 (Eclipse - Audio Reactive / Particle System)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2101561987 (ASCENSION | Dual Monitor, Customizable, Audio Reactive)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2578177163 (GHARLIERA (updated) | 4k, Customizable, Audio Reactive)

## Not found

- `localization` in a project.json: only forum guides, no item.
- `autosort` / `customsortorder`, `reflected`, and the newer particle initializer keys (`octaves`, `huenoise`, `saturationnoise`, `valuenoise`,
  `sizereductionamount`, `arcamount`, `arcdirection`): they cannot be searched by title. Download a batch and filter with `inventory.py`.

## Result of the 2026-11-18 batch

3379612251 and 3379618882 (Foggy Graveyard, Foggy Moonlit Graveyard) are the same scene with one invisible object more or less, and their distance fog is also set by 3777414605 and 3455731656, so neither adds coverage and both can be removed. All 39 were installed and rendered. What they cover: `ropetrail` (2709937703, 2711209308, 2734046775, 3371751955), `turbulentvelocityrandom`
(9 items), `mapsequencearoundcontrolpoint` (2750419418), particle child events `eventfollow` / `eventspawn` (5 items), `fogdistance`
(3379612251, 3379618882, 3455731656), `genericimage3` (3410838638). Against live WE under Wine they score 0.1 to 6, the exceptions being
time and particle phase, the Wine red/blue swap of video textures (3302253601) and 3410838638 (see TODO.md). Still not covered by any
installed item: `boids` as a particle operator (the boids items are JavaScript web pages), height fog (`fogheight*`), `rootmotion`,
`skin`, `reflected`, `localization`, `autosort` / `customsortorder` and the newer particle initializer keys.

## For the keys still missing (added 2026-11-18, evening)

`sweep/library_usage.py` counts the names of the TODO lists over every installed package: 24 object and scene keys are still used by no
item (`fogheight*`, `rootmotion`, `skin`, `reflected`, `autosort`, `customsortorder`, `uvscale`, `uvscrolling`, `projectlayer`, `fadesize`,
`maxtoemitperperiod`, `outputcontrolpoint0` and the particle initializer keys `octaves`, `huenoise`, `saturationnoise`, `valuenoise`,
`sizereductionamount`, `arcamount`, `arcdirection`) and the shaders `minimal`, `minimalalpha`, `flatpoint`, `wireframe`, `occlusiontest`,
`volumetricsback`, `volumetricsfront`. They cannot be searched by title, so these are the newest 3D scenes (fog, post processing and
camera features show up there first, "Backrooms" scenes are the likeliest users of fog) and a sample of the newest scenes of any kind, which
come from the current editor. Scan them with `library_usage.py` after downloading and keep what hits.

### Newest 3D scenes

- https://steamcommunity.com/sharedfiles/filedetails/?id=3838782617 (Halo Ring (POST-PROCESSING UPDATE))
- https://steamcommunity.com/sharedfiles/filedetails/?id=3840037400 (JBL Speaker Mayhem)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3823150994 (Medusa's Retreat)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3816056554 (Pacifica Tropical Float | Interactive 3D)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3804143578 (Audio Reactive Neather Portal)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3797107170 (Heartstone of the Enchanted Grove)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3791269643 (The Backrooms [3D])
- https://steamcommunity.com/sharedfiles/filedetails/?id=3790390796 (Gray Place)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3786805094 (Backroomsik)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3786822185 (Faraway Tower 4k | Seamless Day/Night Cycle)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3797864375 (ULTRAKILL menu)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3806319965 (SAMURAI 2377)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3800262433 (Hasunosora [Yukimau Sora to Nibyou no Eien] 3D Model Scene Wallpaper)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3829728402 (Tekken 2 - Hills)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3824817734 (Tekken 2 - Taj Mahal)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3789276612 (Tekken 2 - Pagoda Temple)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3787702217 (Tekken 2 - Serene Forest)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3786370309 (Tekken 2 - Beach)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3832832004 (BIT.TRIP FLUX - Level 3)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3830487402 (BIT.TRIP FLUX - SUPER - Level 1)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3828643737 (BIT.TRIP FLUX - META Level 1)

### Newest scenes of any kind (sample, 2026-11-18)

- https://steamcommunity.com/sharedfiles/filedetails/?id=3842176040
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842175279
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842175082
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842173669
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842170419
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842170144
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842169943
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842169480
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842167850
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842166217
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842165914
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842163923
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842163907
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842162343
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842161094
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842161068
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842157904
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842156434
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842154276
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842152189
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842152124
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842150998
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842150379
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842149357
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842148357
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842142472
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842140614
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842140099
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842139288
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842136435
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842136172
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842135882
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842135680
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842134525
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842132523
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842130231
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842129711
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842129520
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842127781
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842127010
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842123859
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842122080
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842121199
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842120397
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842119828
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842119592
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842117916
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842117593
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842114667
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842114709
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842114514
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842113903
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842111648
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842110281
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842107465
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842106679
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842104910
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842104197
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842103342
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842102270
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842097100
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842095316
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842094513
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842093985
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842093112
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842091088
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842090462
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842090205
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842083047
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842081268
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842080227
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842074308
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842069894
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842068528
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842065964
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842064171
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842064064
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842063126
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842062979
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842061905
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842061465
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842060633
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842058965
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842058894
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842058061
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842057008
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842055571
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842055319
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842054116
- https://steamcommunity.com/sharedfiles/filedetails/?id=3842053398

## Second search, 2026-11-19

The keys and shaders still used by no installed item are in `library_usage.py`. These are workshop pages found by title and by tag filters (asset packs, 3D scenes), not checked for the names. Already installed items are left out.

### Particle asset packs (operators, initializers, emitters no scene reaches)

- https://steamcommunity.com/sharedfiles/filedetails/?id=2097947622 (Responsive Particles (Asset))
- https://steamcommunity.com/sharedfiles/filedetails/?id=2446173390 (Chaotic Particles | Asset pack)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2795625020 (Custom Snow Particles)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3425513830 (seekay Particles)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3349749669 (Particles (Hao))
- https://steamcommunity.com/sharedfiles/filedetails/?id=2761147720 (Sleeping ZZZ Particle)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2119353807 (Cyber Space Particle Pack)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2100742129 (Asset Pack - Various Particle Systems (Audio Reactive))
- https://steamcommunity.com/sharedfiles/filedetails/?id=2098180951 (Shuriken Cursor (Asset Pack))
- https://steamcommunity.com/sharedfiles/filedetails/?id=3276168588 (Paintball Splatter Asset Pack)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3511777100 (3D Cursor Interaction)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2446129945 (Simple Rain Droplets | Asset pack)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2446163257 (Simple Glass Shards | Asset pack)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2446158253 (Simple Cursor Trails | Asset pack)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2475446342 (Frost | Asset)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3451729699 (My Butterfly Preset - FPS Friendly Butterflies)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2566099428 (Butterfly)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3703513263 (Atrox Asset Pack)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3629186919 (Asset | Media Info. (Collection))

### Particle physics and collisions (collisionbounds, collisionmodel, inheritvaluefromevent, maintaindistancebetweencontrolpoints)

- https://steamcommunity.com/sharedfiles/filedetails/?id=3074097911 (Collision (Foxbyte))
- https://steamcommunity.com/sharedfiles/filedetails/?id=3578071706 (Particles (Seyul))
- https://steamcommunity.com/sharedfiles/filedetails/?id=2754749609 (Particle Wave (pupsi))
- https://steamcommunity.com/sharedfiles/filedetails/?id=3350036041 (Noise Waves)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2167267228 (Bouncing Beebles)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3342810240 (MikuBounce)

### Lens flare (the sprite object with an occlusion test, shaders occlusiontest and flatpoint)

- https://steamcommunity.com/sharedfiles/filedetails/?id=2105295491 (Flare (asset pack, fug4life))
- https://steamcommunity.com/sharedfiles/filedetails/?id=2081838461 (Lens Flare (asset pack, fug4life))
- https://steamcommunity.com/sharedfiles/filedetails/?id=1302449230 (Lens Flares)
- https://steamcommunity.com/sharedfiles/filedetails/?id=1450038066 (Lens Flare)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2946394270 (lens flare test)

### Wireframe (shader wireframe)

- https://steamcommunity.com/sharedfiles/filedetails/?id=2233335275 (3D Render / Wireframe Interactive Background)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2558300571 (Sound Core - Wireframe)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3521003583 (Wireframe F-14 (reactive))
- https://steamcommunity.com/sharedfiles/filedetails/?id=2344993255 (Sound Active Neon Wireframe N64 Logo)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3706712936 (wireframe -alexandr)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2182216032 (F1 Wireframe)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3828160622 (Ducati Panigale V4 S - Wireframe Blueprint 2K)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2696137358 (Wireframe Matrix)

### 3D scenes likely to use fog, reflections and sorting (fogheight*, reflected, autosort, customsortorder)

- https://steamcommunity.com/sharedfiles/filedetails/?id=3784853441 (Walking in Silent Hill [3D PS1])
- https://steamcommunity.com/sharedfiles/filedetails/?id=3429481890 (Majora's Mask 3D: Full 3 Day Circle / Clock Town)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2868741903 (Luigi's Mansion)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2726424530 (Super Mario 64 - Hazy Maze Cave)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3696819731 (Wuhu Island)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3598757490 (Animal Crossing - Seasons)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2765364591 (Pikmin - Rainy Day)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3633208602 (Banjo-Kazooie - Spiral Mountain)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3562141459 (Pokemon - Deep Sea Dive)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3708206626 ([Day/Night] Sonic Rooftop Boost Run)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3759507080 ([Day/Night] Sonic Frontiers Track Boost Sliding)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3706286085 (Sonic AKIBA Boost Run)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3779738034 (Lone House Visualizer LIGHTNING)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3750715858 (Atmosphere for all planet's)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3756568453 (Disney Infinity Lion King Sky)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3769901818 (portal 1 wallpaper)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3768644099 (Wheatley Portal 2)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3752656641 (AUTOPHOBIA)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3627548580 (YomoledetCore)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3229704729 (Interactive Boat [ft. Sharks])
- https://steamcommunity.com/sharedfiles/filedetails/?id=3042865984 (Rainy Reflections (5K+))
- https://steamcommunity.com/sharedfiles/filedetails/?id=3777472966 (Mirroring Blue [4K])
- https://steamcommunity.com/sharedfiles/filedetails/?id=3818960870 (Starry Night Sky Over Calm Mountain Lake - Mirror Reflection)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3820666286 (Alpine Lake Mirror Reflection at Dawn)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3818898275 (Misty Turquoise Mountain Lake at Sunrise)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3779727984 (Tekken 2 - Mirror Darkness)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3774679651 (Tekken 2 - Church Sanctuary)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3773475892 (Tekken 2 - Eternal Darkness)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3773460377 (Tekken 2 - Athens)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3773223906 (Tekken 2 - Arizona Desert)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3773194576 (Tekken 2 - Akihabara)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3773189398 (Tekken 2 - Morning Fields)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3772906589 (Tekken 2 - Hong Kong Rooftop)

### Skeletons and puppets (rootmotion, skin)

- https://steamcommunity.com/sharedfiles/filedetails/?id=3344633036 (Spooky Scary Skeletons Rave 3D)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3292370168 (Human Skeleton Media Player (Hope))
- https://steamcommunity.com/sharedfiles/filedetails/?id=2586970359 (Skeletal Pirates)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3730573372 (Noli Fordus 3d)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3497020137 (Maplestroy Len Skeletal Wallpaper)

## Second search, 2026-11-19 (search terms through the workshop browse pages, Scene filter)

Chosen by title for the features still unused after the 576 item check; none is installed. Titles only, nothing was read from the item pages.

### Wireframe models (shader `wireframe`, skinned or 3D meshes)

- https://steamcommunity.com/sharedfiles/filedetails/?id=1951234170 (Mega man X Wireframe)
- https://steamcommunity.com/sharedfiles/filedetails/?id=1873740462 (Evilgit's Camaro Wireframe)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2506476079 (Kali Linux Dragon Wireframe)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2506487201 (Kali Linux Dragon Wireframe RGB)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3043646453 (Viggen Wireframe w/ Clock)
- https://steamcommunity.com/sharedfiles/filedetails/?id=1763128583 (Evilgit's Mercedes SLS Wireframe)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2491009236 (Wireframe Crow Sunset)
- https://steamcommunity.com/sharedfiles/filedetails/?id=1390347326 (dragon wireframe)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2471231406 (Cobra MKIII (Wireframe))
- https://steamcommunity.com/sharedfiles/filedetails/?id=3386589875 (Wire frame contour)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3789887620 (Initial D 180SX Wireframe)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2850659583 (Spinning WireFrame Skull in space Retro)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2781199619 (WIREFRAME)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2911826319 (wireframe pool 1)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2509526625 (Glitchpunk Wireframe)
- https://steamcommunity.com/sharedfiles/filedetails/?id=1539649105 (Living Wires)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2271105076 (Elf Yamada (X-Ray))

### Volumetric and fog (`volumetricsfront` / `volumetricsback`, scene fog)

- https://steamcommunity.com/sharedfiles/filedetails/?id=3788396918 (ULTRAKILL Volumetric Skybox Update#1)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3218307682 (Volumetric 3D Saul Goodman)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3047514905 (NVE Volumetric Clouds Ferris Wheel FiveM)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3498021730 (Roblox Fog Background)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2714432489 (BT-7274 #1)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3669898631 (The Predator 2018 - Fog, Breathing, Plasma)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2860628282 (Papa Emeritus IV (God Rays, Smoke, Mist))

### Fireworks, explosions and disintegration (child particles on death or events: `inheritvaluefromevent`, `eventspawn`, `eventdeath`)

- https://steamcommunity.com/sharedfiles/filedetails/?id=1827505084 (Sunset Fireworks)
- https://steamcommunity.com/sharedfiles/filedetails/?id=1121395265 (Night Fireworks)
- https://steamcommunity.com/sharedfiles/filedetails/?id=932721232 (City Fireworks (1080p))
- https://steamcommunity.com/sharedfiles/filedetails/?id=2211758200 (Late Night Fireworks)
- https://steamcommunity.com/sharedfiles/filedetails/?id=1987040704 (Touhou Fireworks (update))
- https://steamcommunity.com/sharedfiles/filedetails/?id=2016302323 (Disney Castle's Fireworks)
- https://steamcommunity.com/sharedfiles/filedetails/?id=1712800489 (Under The Fireworks)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2499894176 (Fireworks, Water, and Reflections)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2017210461 (Smoke Bomb Explosion)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3057161326 (Sand Explosion)
- https://steamcommunity.com/sharedfiles/filedetails/?id=1406565117 (planet explosion)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2658669243 (Star explosion)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2183323100 (Colour Explosion)
- https://steamcommunity.com/sharedfiles/filedetails/?id=1591221329 (Universe Colorful Explosion 4K)
- https://steamcommunity.com/sharedfiles/filedetails/?id=1779280331 (Halo Infinite Hologram Explosion [Effects])
- https://steamcommunity.com/sharedfiles/filedetails/?id=1151182276 (Explosion Time)
- https://steamcommunity.com/sharedfiles/filedetails/?id=1442324186 (Explosion)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3054361461 (Disintegrate)
- https://steamcommunity.com/sharedfiles/filedetails/?id=1830403378 (Disintegrating Planet Wallpaper)
- https://steamcommunity.com/sharedfiles/filedetails/?id=1829595328 (Disintegrating Planets Wallpaper)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3230661298 (Disintegrated Audi R8)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2687595734 (Dissolving David)
- https://steamcommunity.com/sharedfiles/filedetails/?id=1531623124 (Dissolved)

### Bouncing and colliding particles (`collisionbounds`, `collisionmodel`)

- https://steamcommunity.com/sharedfiles/filedetails/?id=1983629268 (Bouncing Geometric Colors)
- https://steamcommunity.com/sharedfiles/filedetails/?id=1674494105 (Bouncing Gameboys)
- https://steamcommunity.com/sharedfiles/filedetails/?id=1828822492 (Bouncing Penguins)
- https://steamcommunity.com/sharedfiles/filedetails/?id=1609979710 (Bouncing SEGA Genesis/MegaDrive Logo)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3651220444 (You are an Idiot! (Bouncing Windows))
- https://steamcommunity.com/sharedfiles/filedetails/?id=3149093579 (Bouncing Aboba logo)
- https://steamcommunity.com/sharedfiles/filedetails/?id=1228206472 (Falling Balls - Minimal Animation)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2992471096 (basket BALLS)
- https://steamcommunity.com/sharedfiles/filedetails/?id=1686099015 (awesome neon balls)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2924507825 (trail and balls 4k)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3594400060 (Space Balls)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3325133961 (Pinball On Fire)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3325194687 (PinBall 3 Neon)
- https://steamcommunity.com/sharedfiles/filedetails/?id=1179701351 (water physics)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3294859162 (Abstract clothes physics)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3219997380 (Neostesia2200 (Physics/Customizable/Audio))
- https://steamcommunity.com/sharedfiles/filedetails/?id=2725445688 (Christmas Tree Balls)

### Ribbons, tails, tentacles and chains (rope particles with control points: `inheritcontrolpointvelocity`, `outputcontrolpoint0`)

- https://steamcommunity.com/sharedfiles/filedetails/?id=3433663962 (Solar Ribbons)
- https://steamcommunity.com/sharedfiles/filedetails/?id=1578667742 (Relaxing Ribbons)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2255493085 (rain_ribbons)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2006028631 (Flare Ribbon)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3070044589 (Platinum PS3 Ribbons)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3070088594 (PS3 Ribbons Alt. Midnight Blue)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2631921980 (Carbon Rainbow Ribbon)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2130646467 (Falling tentacles)
- https://steamcommunity.com/sharedfiles/filedetails/?id=1898469043 (Tentacles)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2706737012 (The Sacred Path of Wiggly Squiggly Tentacles)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2011856843 (Barb Wire)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2397471275 (Birds on a wire)
- https://steamcommunity.com/sharedfiles/filedetails/?id=1592536730 (4K Ouroboros (Single Snake) [Audio Visualizer])
- https://steamcommunity.com/sharedfiles/filedetails/?id=1906229271 (Wlop_snake)

### Plasma, aurora and noise (colour noise keys `huenoise`, `saturationnoise`, `valuenoise`, `octaves`)

- https://steamcommunity.com/sharedfiles/filedetails/?id=2077705149 (Plasma)
- https://steamcommunity.com/sharedfiles/filedetails/?id=1824905481 (Plasma)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3563717513 (Neon plasma)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3651791268 (Neon Plasma Flow (Purple & Blue))
- https://steamcommunity.com/sharedfiles/filedetails/?id=2794059616 (CyberTron Plasma)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2820299376 (Plasma Wall)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3465759860 (Microsoft Plasma)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2303687518 (Plasma pulse)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2898041437 (The Plasma Ball 4k)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3587864563 (Plasma wave arching)
- https://steamcommunity.com/sharedfiles/filedetails/?id=1106398361 (Aurora Mark 2)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2897774210 (Aurora)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2661270342 (Aurora of Dreams [4K])
- https://steamcommunity.com/sharedfiles/filedetails/?id=3374523158 (Aurora audio-responsive interactive)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2373851891 (Aurora Borealis 2021)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2315611947 (Aurora Borealis - Stars Speak Through Me)

### 3D models and skinned characters (`skin`, `reflected`, `projectlayer`)

- https://steamcommunity.com/sharedfiles/filedetails/?id=1393118136 (Widowmaker 3D Model)
- https://steamcommunity.com/sharedfiles/filedetails/?id=1393126184 (succubus 3d model)
- https://steamcommunity.com/sharedfiles/filedetails/?id=1116079666 (Shrek 3d model)
- https://steamcommunity.com/sharedfiles/filedetails/?id=904493969 (Tank 3D Model)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2859639752 (Sonic The Hedgehog Spinning Retro 3D Model)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2234141782 (Steve Animated |Minecraft|)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3773014937 (Zhu Yuan Bouncing Car by givex_3d)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3241694527 (3D Animated Furry wallpaper)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2284772463 (Mirror)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2025883106 (Reflection)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3435272844 (Reflections in the Void)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3644280276 (A Solitary Reflection [4K])

## Third search, 2026-11-19 (browse pages, Scene filter, search terms for the features still unused)

Titles only; most were found by a feature related word, so some will use none of the keys. None is installed.

### Trails, comets, shooting stars and meteors (rope and trail renderers: `fadesize`, `inheritcontrolpointvelocity`)

- https://steamcommunity.com/sharedfiles/filedetails/?id=2418847940 (Light trails)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2645196966 (Light trail [4K HDR])
- https://steamcommunity.com/sharedfiles/filedetails/?id=1988319105 (Trailing Light)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3133056935 (Star Trails)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3486423313 (Clock Light Trails)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2884500549 (Azure Comets)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3290120023 (The Comet)
- https://steamcommunity.com/sharedfiles/filedetails/?id=1414760543 (The Comet)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2842221204 (Halleys Comet 4K)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3460288822 (A Comet Between Us [4K])
- https://steamcommunity.com/sharedfiles/filedetails/?id=2643453063 (Sunrise and Comet)
- https://steamcommunity.com/sharedfiles/filedetails/?id=1970575596 (Shooting Stars)
- https://steamcommunity.com/sharedfiles/filedetails/?id=870033087 (Shooting Stars)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2200901197 (Shooting Stars)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2432945339 (Shooting Stars)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3280772602 (shooting stars)
- https://steamcommunity.com/sharedfiles/filedetails/?id=1464812631 (Shooting Stars)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2216878098 (Shooting Stars)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3040523078 (Shooting Stars [4K])
- https://steamcommunity.com/sharedfiles/filedetails/?id=3175673912 (Shooting Stars)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2911276377 (Shooting Stars)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2424345500 (Shooting Stars)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2148929809 (Shooting Stars)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2410004900 (Shooting Stars)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2899685626 (Meteor Shower [4K])
- https://steamcommunity.com/sharedfiles/filedetails/?id=3472694189 (Colorful Meteor)
- https://steamcommunity.com/sharedfiles/filedetails/?id=1266635744 (Meteor Shower)
- https://steamcommunity.com/sharedfiles/filedetails/?id=1844667902 (Meteor Shower)
- https://steamcommunity.com/sharedfiles/filedetails/?id=1640090291 (Meteor Shower Vortex)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2871310556 (Meteor Shower 4K)
- https://steamcommunity.com/sharedfiles/filedetails/?id=1897976701 (A meteor shower)
- https://steamcommunity.com/sharedfiles/filedetails/?id=1422676748 (Meteorite Fall)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2034302504 (Sky Meteor)

### Collisions and confetti (`collisionbounds`, `inheritvaluefromevent`, child particles)

- https://steamcommunity.com/sharedfiles/filedetails/?id=1911651064 (Collision)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2573884635 (Collision Chaos: Past)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2571052738 (Collision Chaos: Present)
- https://steamcommunity.com/sharedfiles/filedetails/?id=1535375765 (Elemental Collision)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3808198010 (ConfettiCannons dynamic wallpaper)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2833456282 (Neon Confetti)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3763925448 (Party confetti)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3552259317 (Confetti mess)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2014990529 (Confetti - All Songs)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2115706970 (Meditation [4K] Warrior Girl (audio react confetti))
- https://steamcommunity.com/sharedfiles/filedetails/?id=3129117636 (fun confetti yay)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2290232252 (Witcher sound/particles/clock)
- https://steamcommunity.com/sharedfiles/filedetails/?id=1865984761 (Particles and bars visualizer (Vell))
- https://steamcommunity.com/sharedfiles/filedetails/?id=3470636570 (particle1-dom)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3470640627 (particle2-dom)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2986930871 (RGB particles)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2874252250 (Particle)

### Particles from an image, pixels and sand (`layerimage` emitter)

- https://steamcommunity.com/sharedfiles/filedetails/?id=969989607 (Touka Kirishima - Image + Particles)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2390415519 (Razer images with Particles 4k)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3793923399 (DELTARUNE - Forgotten (Optimized Image Version))
- https://steamcommunity.com/sharedfiles/filedetails/?id=3547458795 (Deltarune - IMAGE_FRIEND)
- https://steamcommunity.com/sharedfiles/filedetails/?id=1568648985 (Shimmering Particles)
- https://steamcommunity.com/sharedfiles/filedetails/?id=1311303308 (002 with particles)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2908791635 (pixel rain)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2164591875 (Pixel Falls)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3122339805 (Pixels)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3332091404 (Pixels - Green Forest)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3332134722 (Pixels - Autumn Orange)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3332116574 (Pixels - Snow Blue)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3257170614 (Femtanyl Pixels Preset)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3145527226 (Frieren Pixels)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3047405322 (SandBlack [4k])
- https://steamcommunity.com/sharedfiles/filedetails/?id=3455562497 (SandBlack. 2)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3114782081 (SandBlack(4k))
- https://steamcommunity.com/sharedfiles/filedetails/?id=3166501666 (SandWhite [4K])
- https://steamcommunity.com/sharedfiles/filedetails/?id=3102399744 (Black Sand [4K])
- https://steamcommunity.com/sharedfiles/filedetails/?id=3525654262 (Dreamgrain - Fluid Gradient Sand)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2646159144 (Shifting Sands)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2233920230 (Sand dunes)

### Lightning and thunderstorms (electric arcs between control points)

- https://steamcommunity.com/sharedfiles/filedetails/?id=3573121253 (Red Lightning Madness)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3553906387 (lightning girl -alexandr)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2809483845 (Tokyo Tower Raindrops with Lightning 32:9)
- https://steamcommunity.com/sharedfiles/filedetails/?id=1797578290 (Mjolnir-Lightning)
- https://steamcommunity.com/sharedfiles/filedetails/?id=1138204224 (The Unknown ( lightning ))
- https://steamcommunity.com/sharedfiles/filedetails/?id=3050719492 (Little Nightmares 2 - Thunderstorm 4k)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2471321039 (Oriental Thunderstorm | 4K)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3386566944 (Ferrari F40 In Thunderstorm 4K HD)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2676569042 (Thunderclap and Flash | Demon Slayer)

### 3D models and rotating objects (`skin`, `customsortorder`, `projectlayer`)

- https://steamcommunity.com/sharedfiles/filedetails/?id=2871071035 (Rotating 3D Model Oshawott)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2439567018 (3D Rotating Mario Block)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3023355819 (Rotatable Mermaid Model)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3306611621 (Rotating 3D Pyramid)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2439758144 (3D Rotating Crash Bandicoot Crate)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2847398055 (Glowing D20 Rotation)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2400751979 ([3D] Rotating Celeste Mountain (WIP))
- https://steamcommunity.com/sharedfiles/filedetails/?id=3085041331 (Ultrakill Rotating Plushie)
- https://steamcommunity.com/sharedfiles/filedetails/?id=1393639250 (Harley Quinn - 3D model)
- https://steamcommunity.com/sharedfiles/filedetails/?id=1393693088 (Lara Croft - 3D model)
- https://steamcommunity.com/sharedfiles/filedetails/?id=859106020 (3D Model Testing)
- https://steamcommunity.com/sharedfiles/filedetails/?id=1823513857 (CyberPunk 3D Model Wallpaper)
- https://steamcommunity.com/sharedfiles/filedetails/?id=913683706 (Mass Effect Andromeda Tempest 3D Model)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2374921972 (Earth | 3D)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2819008451 (Tifa 3D Model WIP)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3437487219 (3D Earth - Close Orbit)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3557068717 (Real-Time Earth 3D)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2381183724 (Saturn | 3D)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3378346807 (3D Snowflakes)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3366652064 (3d cartoon night sky)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2903828286 (3D Space Parallax - Rotation)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3036749909 (Sea of Thieves Turntable Player 3D clock)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2823689656 (Chill Turntable Room)

## Fourth search, 2026-11-20 (browse pages, Scene filter; terms: puppet idle animation, breathing, blink, layered animation, light trails, neon streak, light painting, sparkler, pixel sort, image to particles, dissolve, shatter)
Picked by title from about 500 hits; 3 searches before this found none of the 11 keys that `library_usage.py` still lists as unused (`arcdirection`, `autosort`, `customsortorder`, `fadesize`, `huenoise`, `octaves`, `outputcontrolpoint0`, `projectlayer`, `saturationnoise`, `skin`, `valuenoise`, the `layerimage` emitter, `inheritcontrolpointvelocity`, `collisionbounds`, `inheritvaluefromevent`), so expect misses.

### Puppets and layered characters (several animation layers: `autosort`, `index`)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2327387222 (Shinobu Oshino Puppet Animation)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3478875527 (Anime Drinking Coffee |Puppet Animation|)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3312740568 (Hololive En Puppets)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3403770482 (龙卷Tatsumaki-Puppet Version)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3096277901 (Jinx (Adjustable; Puppet Warp) MX)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3237653918 (Raiden Shogun Puppet | Genshin Impact)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3020007687 (Coraline Puppet)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2642405376 (Chamber (Valorant) Layered & Animated)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2592369782 (Fiddlesticks | League of Legends (4K Layered and Animated))
- https://steamcommunity.com/sharedfiles/filedetails/?id=2789540028 (Yoru 2.0 - Valorant Layered & Animated wallpaper)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2917353012 (Jinja, Character Sheet, Animated)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2332120002 (Princess Peach (SFW) with blink animation)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2005085137 (Rosy Wonder (animated & blink))
- https://steamcommunity.com/sharedfiles/filedetails/?id=2165104987 (Gamma (animated and blink))
- https://steamcommunity.com/sharedfiles/filedetails/?id=2582543319 (Puppet Girl)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2137246612 (Puppet)

### Light trails, streaks and sparklers (rope trails: `fadesize`, `inheritcontrolpointvelocity`, `outputcontrolpoint0`)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3451056320 (AI Light Trails)
- https://steamcommunity.com/sharedfiles/filedetails/?id=1561058175 (Trail)
- https://steamcommunity.com/sharedfiles/filedetails/?id=1816587277 (Smoke Trail)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3669322316 (Silksong Menu (Surface): Clock, Audio, Parallax, Trail, Lighting)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3391151823 (Sukuna's Wrath (Audio Reactive, Custom Mouse Trail))
- https://steamcommunity.com/sharedfiles/filedetails/?id=2444136289 (Neon Lines | 4K)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3437297145 (Neon Flow)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3262929046 (Super Mario - Super Star Streak)
- https://steamcommunity.com/sharedfiles/filedetails/?id=1756498744 (Streaks)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3211137425 (Sparklers)
- https://steamcommunity.com/sharedfiles/filedetails/?id=1547576541 (線香花火 [Sparkler])
- https://steamcommunity.com/sharedfiles/filedetails/?id=3651908031 (Neon Blade)

### Pixel sort, image particles, dissolve and shatter (`layerimage` emitter, `collisionbounds`, `inheritvaluefromevent`)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2355262271 (Steel Ball Run Pixel Sort)
- https://steamcommunity.com/sharedfiles/filedetails/?id=1316811773 (Pixelsorted #001)
- https://steamcommunity.com/sharedfiles/filedetails/?id=1342046725 (asuna particles)
- https://steamcommunity.com/sharedfiles/filedetails/?id=1174227561 (Rem Particle)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2332031362 (Storm Trooper | Particles)
- https://steamcommunity.com/sharedfiles/filedetails/?id=1861606998 (Undertale_Sans_digital_dissolve_hoods_chromatic)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3818343044 (Digital Dissolve Portrait - Cyberpunk Neon Pixel)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2285313877 (Dissolve Background Black)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3788881660 (Dissolving into Solitary Landscapes)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3775689626 (Shattered Reality)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2785063074 (Shattered - Shimeji Simulation)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2108440683 (Shattered Glitch.)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3228223064 (Shangri-La: Weathermon shattering)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2184258282 (Fiora Shattering Live)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2988569449 (Shattered reflections [AR] [Customizable])
- https://steamcommunity.com/sharedfiles/filedetails/?id=2950418000 (Cosmic Shatter)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3707520252 (Shattered Wings)

## Fifth search, 2026-11-20 (most subscribed and trending Scene pages, plus terms: string lights, tentacle, hair physics, cloth simulation, plasma ball, hologram, mirror reflection, projection)
The fourth search's 45 items used none of the 11 unused keys; this one is again picked by title.

### 3D, real time and simulation scenes (`skin`, `projectlayer`, `customsortorder`, `reflected`)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3509243656 (三体实时演算 Three-Body problem - SYKM)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3754844517 (巨构 Megastructure)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3388854861 (3D projection of a rotating 4D cube)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2776044734 (Earth-Moon simulation (alpha))
- https://steamcommunity.com/sharedfiles/filedetails/?id=2842580467 (Red Black Hole Simulation)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3174523084 (Mobius Hologram)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3172996263 (Donut Hologram)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2981249186 (4K SCI-FI Black Hole)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3603712208 (Dreamcore Train [ 3 scenes in 1 ] (4K))
- https://steamcommunity.com/sharedfiles/filedetails/?id=3151551777 (Persona 3 Reload [4K + Day/Night cycle])
- https://steamcommunity.com/sharedfiles/filedetails/?id=2955378002 (Real time Persona 5 Tokyo Transition screen + Weather)

### Strings, plasma and electric effects (colour noise keys `huenoise`, `saturationnoise`, `valuenoise`, `octaves`, rope trails)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2430938726 (neon pink strings)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3564646762 (Black Strings)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2249956017 (Strings | shiver)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3817531673 (strings)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3577379974 (ANALOG STRING)
- https://steamcommunity.com/sharedfiles/filedetails/?id=1912400389 (Sparkling String Lights)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3780546686 (Plasma Ball [HUE_45])
- https://steamcommunity.com/sharedfiles/filedetails/?id=2367332288 (Sci-Fi Plasma ball)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2195952774 (Plasma reactor)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2627951791 (Plasma Planet)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2760991565 (Plasma Dream [VERTICAL])

### Holograms and glitch (`wireframe`-like shaders, noise keys)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3420277613 (Hatsune Miku | GLITCHED HOLOGRAM)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3238423642 (Katana Girl with Hologram (Adjustable; 4k; Cyberpunk Samurai) MX)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2928372747 (Hologram Audio Visualiser)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2171575058 (Halo Infinite - Hologram Explosion [4K])
- https://steamcommunity.com/sharedfiles/filedetails/?id=2776740973 (Cyber_2077_hologram)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3814916497 (Cyberpunk Hologram Girl Soulkiller 4K)

### Reflections (`reflected`, `projectlayer`)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3484360173 (Nissan Silvia (S13) (1988) - Tokyo Reflections by ado)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2790954928 (雨后倩影 rain reflection)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2913733540 (Sakura Reflections)

### Cloth, hair and tentacles (rope particles, puppet physics)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2202167932 (fluttering cloth)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2124530971 (Avatar Korra (Parallax with flowing water,cloth,hair))
- https://steamcommunity.com/sharedfiles/filedetails/?id=3329365453 (ethereal environment with cloth | SalyutSash)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3030716670 (Specks tentacle)
- https://steamcommunity.com/sharedfiles/filedetails/?id=1399915796 (Octopus Arm)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2612900829 (Cthulu)

## Sixth search, 2026-11-20 (browse pages, Scene filter; terms: fireworks, explosion sparks, sparkler, confetti burst, bouncing balls, pinball, physics collision, billiards, cursor trail, mouse follow particles, magic wand, comet tail, disintegrate, thanos snap, ash particles, fountain, rainbow arc, aurora, skeletal 3d model animation, orbit solar system)
Picked by title again, the fountain and rainbow arc searches gave only art and game names.

### Fireworks, sparks and bursts (`inheritvaluefromevent`, `arcdirection`, `fadesize`, event-spawned particles)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3158396480 (EVA_fireworks_00)
- https://steamcommunity.com/sharedfiles/filedetails/?id=1509315822 (explosion)
- https://steamcommunity.com/sharedfiles/filedetails/?id=1446710863 (spark)
- https://steamcommunity.com/sharedfiles/filedetails/?id=1155007074 (Spark)
- https://steamcommunity.com/sharedfiles/filedetails/?id=1939048138 (spark)
- https://steamcommunity.com/sharedfiles/filedetails/?id=1751126424 (Ambient Spark)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3719944215 (chaos spark -alexandr)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2901611072 (sparkler)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3787374942 (krea_sparkler)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3420081340 (Sparklers at midnight [Pixelart])
- https://steamcommunity.com/sharedfiles/filedetails/?id=3790210387 (Confetti Marionette)
- https://steamcommunity.com/sharedfiles/filedetails/?id=1707281301 (color burst)
- https://steamcommunity.com/sharedfiles/filedetails/?id=1520667728 (Color-Burst)

### Bounce, pinball and collisions (`collisionbounds`, collision operators)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3707099506 (Bouncing Ball)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2862907104 (Bouncing Ball)
- https://steamcommunity.com/sharedfiles/filedetails/?id=1357053580 (Bounce)
- https://steamcommunity.com/sharedfiles/filedetails/?id=1257556180 (Bouncing)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3218432457 (ROG_pinball)
- https://steamcommunity.com/sharedfiles/filedetails/?id=1844764799 (pinball)
- https://steamcommunity.com/sharedfiles/filedetails/?id=1182359990 (Mixed Physic)
- https://steamcommunity.com/sharedfiles/filedetails/?id=1321007898 (Collision "Animated")
- https://steamcommunity.com/sharedfiles/filedetails/?id=1372882247 (Stellar Collision - Animated)
- https://steamcommunity.com/sharedfiles/filedetails/?id=1922353429 (Planet Collision ( animated ))
- https://steamcommunity.com/sharedfiles/filedetails/?id=3507430493 ([High-definition] Live wallpaper Billiard table)

### Cursor trails, comets and followers (`inheritcontrolpointvelocity`, control point particles)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2785001619 (Orange Space [4K] | Cursor Trails)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2188590095 (Solar Squad Gaming CURSOR TRAIL)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3495359022 (BMW E36 (Cursor trails))
- https://steamcommunity.com/sharedfiles/filedetails/?id=2228886285 (Fantasy Mouse Particle)
- https://steamcommunity.com/sharedfiles/filedetails/?id=1817227968 (MouseFollowingClouds)
- https://steamcommunity.com/sharedfiles/filedetails/?id=1235621691 (Blue-Black Mouse Cursor Particle System)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3422624189 (kinich (mouse follow))
- https://steamcommunity.com/sharedfiles/filedetails/?id=2760868688 (Cyberpunk Night City Sunset MouseParticles)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2778279087 (StormTrooper (Mouse follow light))
- https://steamcommunity.com/sharedfiles/filedetails/?id=949298966 (KappaPride Mouse Particles Twitch Emote)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2826041300 (Megumin Konosuba (Magic wand customization))
- https://steamcommunity.com/sharedfiles/filedetails/?id=3347093432 (Tyler, the Creator - NEW MAGIC WAND)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2233139692 (Comet)
- https://steamcommunity.com/sharedfiles/filedetails/?id=1084389587 (Comet)
- https://steamcommunity.com/sharedfiles/filedetails/?id=1124418305 (Comets)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3717542159 (comet)

### Disintegration, ash and particle systems (`layerimage`, `autosort`, noise keys)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2051483319 (Disintegration)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3644470894 (MOLOCH_OVERWRITE [4K])
- https://steamcommunity.com/sharedfiles/filedetails/?id=1905237819 (Snapped)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2365090918 (Grandma get's thanos snaped [2-monitor + animated])
- https://steamcommunity.com/sharedfiles/filedetails/?id=2082242232 (Red Berserk Guts background with rippling eye and ash particles)
- https://steamcommunity.com/sharedfiles/filedetails/?id=1711685438 (Neon Ash)
- https://steamcommunity.com/sharedfiles/filedetails/?id=3606338371 (Emberborn: Rise from Ashes)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2969553672 (Dancing Particles)
- https://steamcommunity.com/sharedfiles/filedetails/?id=1513171668 (particles)
- https://steamcommunity.com/sharedfiles/filedetails/?id=1552599431 (Music Visualizer Particles)

### 3D models and orbits (`skin`, `projectlayer`, `customsortorder`)
- https://steamcommunity.com/sharedfiles/filedetails/?id=1616002548 (3D Model)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2730092474 (Skelet)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2975983086 (Skelet vibin')
- https://steamcommunity.com/sharedfiles/filedetails/?id=2777419470 (Solar System Orbit Animation)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2575138956 (Solar System)
- https://steamcommunity.com/sharedfiles/filedetails/?id=1444754363 (Solar System with particles)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2451081340 (Audio Responsive Solar System)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2837372863 (The solar system)
- https://steamcommunity.com/sharedfiles/filedetails/?id=2155673318 (Outer Wilds Solar System)
