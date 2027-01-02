# lvl-sound

Read [README.md](README.md) for what this is. This file is what to know before changing it.

## Tenets

Those of lvl and gft, which both build this into themselves:

1. **Memory is the caller's.** `Arena` and `Heap` hand out blocks they are given. Nothing allocates while playing:
   TinySoundFont's allocator asserts that a heap is installed, and one is only while opening and closing.
2. **JSON is the source of truth**, and the format has a `version`. `json.hpp` is a template over the caller's
   `nlohmann::basic_json`, so that theirs stays in their arenas. It includes none itself.
3. **No virtual dispatch, no `std::function`, no exceptions.** What is wrong with a file is a `Status`, what is wrong with
   the program is a `LVL_SOUND_ASSERT`.
4. **Data-oriented.** Plain structs, free functions over them.
5. **No made-up music.** Songs, sounds and presets are people's to make. Tests use plain tones.

It depends on neither lvl nor a game, nor on a windowing or UI library. `//sound` opens no device and reads no recordings
either: that is `//playback`, a library of its own, and the only one with miniaudio in it.

## Where things are

| header | what |
|---|---|
| `element.hpp` | the element types, one table of ports, parameters and pattern sizes that files and editors work from |
| `game_signal.hpp` | what a game says about itself, each from 0 to 1. What each means is written there: a game has to keep to it |
| `song.hpp` | `Song`, and every change that can be made to one. Clips span one packed note table, in the order of scenes and elements, and curves one of points |
| `player.hpp` | renders a `Song`, 64 samples at a time |
| `midi.hpp`, `midi_player.hpp` | reads MIDI files, makes songs of them, and plays them as they are |
| `soundfont.hpp` | `Soundfont` (the samples) and `Sampler` (what plays them). The only place TinySoundFont and stb_vorbis are seen |
| `json.hpp` | songs to and from JSON |
| `recording.hpp` (`//playback`) | `Recording`, read as it plays, and `decode`, all of one at once. WAV, Ogg, MP3 and FLAC |
| `device.hpp` (`//playback`) | `Device`, whose thread calls a function of the caller's for what to play. `kSilent` is for tests |

## To know

- **Adding an element type**: a row in `element.cpp`'s table, its parameter indices in `element.hpp`, a `run_` function and
  a case in `player.cpp`. The JSON follows from the table. Append parameters: their order is that of the enums.
- **Vibrato and pitch modulation are effects on sound**, and not on notes, so they take anything: a soundfont, drums, a
  whole mix. Both read a line of what has been (`kPitchLine`) from a place that moves. Vibrato's swings back and forth,
  which is exact. A pitch that is held has to jump once it runs out of line, and `find_splice` looks for where that is
  heard the least, among jumps of up to a wave of 50 Hz more than the least. It is some 10 to 20 ms late for that, and
  not at all with nothing to change. `pitch_test` measures them wave by wave.
- **A one-shot has to be rendered alike each time**, so randomness comes from the song's seed and the variant.
- **What writes notes has to write the same ones from wherever it is played**: a game skips through what cannot be heard.
  So a note follows from the seed and which step it is, and not from what was played before. An arpeggio starts over with
  each chord, and so cannot begin in the middle of one.
- `render` works with the parameters as the signals have them (`driven_params`), and never with an element's own. One that
  is a choice, or that memory was laid out for, is `fixed`: nothing drives it.
- **Three things move a parameter, and they add up**: a signal says what it is instead of what it is set to
  (`driven_params`), and a wave and a curve of the song's own are added to that (`automate`). What comes of it is held
  within the parameter's range. Waves and curves go by the song's tick and nothing else, so they are right from wherever
  it is played, and work in one-shots, which know of no signals.
- **A curve may have a second one**, for the same parameter and scene, that a signal turns it into (`ParamCurve::second`).
  It is a curve of its own in the table, right after the first, and goes when that does. What counts is somewhere between
  the two by what the signal is (`curve_at` with signals), so the shape changes, where a signal that drives the parameter
  only moves it. A song with one is of version 5.
- **A wave or a curve may jump, and must not click**. What they add follows in some 3 ms (`kEase`), and gains, pans, mixes
  and feedback go from one block's value to the next along a `Ramp`, as steps at each block would be heard too. Give a
  new element's the same. What gives notes does not wait: a note goes by what there is as it begins. Nor do whole numbers.
- An element with no wave or curve renders to the same bits as before there were any: its ramps go nowhere.
- Rules for scenes are looked at once, as a bar begins, while parameters glide. The rule that holds goes on holding a
  little way outside its range.
- A song's file has the least `version` that can read it (`version_of`), so that one with nothing new in it stays as it
  is. What an older reader would not play as it is meant has to raise it.
- Parameters, waves, curves, patterns and notes may be changed between two calls of `render`. Elements, wires and the length of delays
  may not: open another player.
- A soundfont shares its samples with its samplers by a count that is not atomic: open and close them on one thread, or
  under a lock.
- **A soundfont is played from its file**, which the caller has to keep until it is unloaded. An SF2 takes its own size
  and next to nothing besides. TinySoundFont as it comes makes floats of all of it, which was four times that
  (`third_party/patches/tsf_samples_in_place.patch`). Only an SF3 has samples of its own.
- A device's thread calls the function it is given, so what that reads has to be locked against what changes it.
- JavaScript in `EM_ASM` needs `// clang-format off`, which takes `=>` apart otherwise, and nothing notices until a page
  is opened.
- stb_vorbis is compiled in under other names (`soundfont.cpp`), since lvl's and gft's own copies are linked beside it.
- TinySoundFont trusts what is in a file, so `check` looks through its tables first. It also misses the padding of odd
  chunks, which `FileStream` sees to. Its author does not take contributions made with AI: do not send any there.
- stb_vorbis goes on after running out of memory in the comments of a file, hence the patch of it that `//playback` uses.
- `Song` is 36 KiB. WebAssembly's stack is 64 KiB unless told otherwise, so none may be made on it.

## Build

`bazel test //...`, with `--config=asan` and `--config=ubsan`. `bazel build //tools:render_web` for WebAssembly.
`.clang-format` is enforced in CI, with clang-format 18.
