# Aeolus

A WCLAP port of [Aeolus](https://github.com/Archie3d/aeolus_plugin) by Arthur Benilov (GPL-3.0-or-later, release v0.3.0), a pipe organ whose
pipes are computed with the additive synthesis of Fons Adriaensen's Aeolus. It is not an official build.

Build: `scripts/build-port.sh ../aeolus` in `circuit-forge`. There are no submodules.

No stop is drawn at the start, so it is silent until you draw one, as the original.

## Other sounds than the original

**Eight ranks are our own**: the five of the Cornet (`II_cornet1` to `5`) and three that the Mixtures use (`mixtur1` to `3`). Nothing says where the
original's come from. They aren't in the package of stops that the others are from. Ours were designed from what such ranks are in general, not from the
originals' values: `wclap/stops/make.py` writes them. So the Cornet, the Mixtures of Manual III
and I and the Spitz Flute 2, which is a rank of the Cornet, sound different from the original's. `mixtur4` and `mixtur5` were never used
and are left out.

Everything else sounds as in the original, except for these faults that are repaired:

- Drawing a stop while several keys are held started it for the last key only. Now for all of them.
- A coupled note was started, released at once and started again, so it came about 50 ms late.
- The swell reacts to the channels that are chosen for it. Channel 1 never worked.
- CC 120 (all sound off) ends the notes as CC 123 does.
- The output stops just below 100 (+40 dBFS), as some hosts turn anything louder into silence. No registration comes near it at normal settings.

## Changes to the original's code

- **Audio thread**: a new response was prepared there, with memory from the system and all its transforms. The main thread does it now, in small steps, and
  the audio thread takes the finished one over (`Engine::continueReverbIR`). Voices cleared two delay lines of 44100 samples each, now only
  the length that their pipe needs. Notes take no lock.
  After a start, a reset or a new response, the reverb did all its work of the first 4096 samples in a single block (up to 14 ms). It is spread from the start now.
- **Pipes** are generated for the stops that are used, in steps on the main thread (`EngineGlobal::continueUpdatingStops`): on activation at once, later in the
  background. A stop starts to sound when its pipes are there. What a loaded state needs is made in the load if no block has played since the activation (as long
  as an activation, a second and more with all stops), and later in the background: the module asks the host for its main thread right at the load. A new tuning is generated completely before it takes over. The original generated everything at each
  activation, on several threads, and could hang there.
- **Notes end** on deactivation, on `reset`, and when the MIDI channels of a manual change while keys are held.
- **CC 98** could write behind the end of the list of stops. Numbers beyond the last stop are ignored now.
- **States**: the numbers in them are limited, and what is nested too deep is refused. Tuning, scale and the size of the editor are saved in the state, too. The
  original keeps them in a file of settings only, and ignores them in a state.
- **Editor**: it shows the response and the MIDI channels after a state was loaded, tells the host about changes by mouse wheel, and only repaints what changed.
- **Rooms**: Lady Chapel, Elveden Hall, R1 Nuclear Reactor Hall and Sports Centre are left out, as OpenAIR's older pages had stricter terms for them. The other six keep
  their numbers in saved states; a state with one of the four gets the first room, York Guildhall Council Chamber.
- `wclap/aeolus` replaces `fft`, `adsrenv`, `ringbuffer` and `memory`, which were taken from web pages without a licence. They are written new, for the same
  interface, from the known methods. `worker` never starts a thread.

## Load

Average and worst block, in percent of the time that a block of 128 samples lasts, in the first 1.4 s of a chord. Above 100 % a block is late, and the sound drops out if the host
has no reserve. Measured in Node on an Apple M3 Max that other programs also used, each block as the lowest of 12 runs, so a slower computer or a browser needs more.

| Stops, keys, room | 48 kHz | 96 kHz | 192 kHz |
| --- | --- | --- | --- |
| 4 stops, 4 keys, York Guildhall | 10 / 38 | 20 / 81 | 49 / 224 |
| 4 stops, 4 keys, York Minster | 22 / 58 | 41 / 102 | 93 / 255 |
| 27 stops, 10 keys, York Minster | 54 / 97 | 70 / 136 | 139 / 364 |
| all 54 stops, 10 keys, York Minster | 75 / 119 | 102 / 180 | 153 / 398 |

So use 44.1 or 48 kHz. At 192 kHz even four stops drop out now and then. The pipes are always computed at 44.1 kHz, a higher rate only makes the reverb more expensive.
The original computes most of the reverb on a thread of its own, which a page doesn't have.

## Differences

- No organs of your own (`Documents/Aeolus/organ_config.json`), as there is no such folder.
- In a render that is faster than real time, a stop that MIDI draws with CC 98 begins late, or not at all if the host never lets the main thread run.
  The same goes for a state or a response that is loaded in the middle of a render. The stops of the state and of all its sequencer steps are ready, so program changes play
  at once. The plugin can't know that it is a render.
- No MTS-ESP, which needs a program on the computer.
- The icons are drawn new.

## As in the original

- MIDI takes effect at the start of a block.
- The responses are played at the host's sample rate, though they were recorded at 44.1 kHz: at 96 kHz the rooms are shorter and brighter.
- More than 512 voices are not played. Many stops with many keys reach that.
- All instances share tuning and editor size.
