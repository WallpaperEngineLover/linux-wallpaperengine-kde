# Sound objects
A list of sound files and how they are played (`Render/Objects/CSound.cpp`).

- sound: a file name or an array of them
- volume: 0.0 - 1.0
- playbackmode: `loop` (also for a missing or unknown value), `random` or `single`. A single file on `loop` repeats, with several
  files the next one is picked at random when one is over; `random` waits between two sounds, `single` plays once
- mintime, maxtime: the seconds `random` waits, a random time between the two (default 1 and 5)
- startsilent: nothing plays until a script starts it
- spatialization, attenuation, mindistance: the sound comes from the object's place and gets quieter with the distance
- muteineditor: the original editor's preview leaves the sound out

Every value but `sound` and `playbackmode` can be bound to a user property.
