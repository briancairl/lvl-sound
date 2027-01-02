# <img src="docs/icon.png" width="32" height="32" alt=""> lvl-sound

Songs, sound effects, MIDI files and soundfonts, synthesized as they play. A C++20 library shared by the
[lvl](https://github.com/briancairl/lvl) editor, where songs are made, and the games that play them.

- **Songs** are elements wired together: sequencers, piano rolls and drums into oscillators and soundfont instruments,
  through delays, reverbs, vibrato and pitch modulation, to a speaker. Each has up to eight scenes, which change on the
  bar.
- **Music that writes itself**: random walks, Euclidean rhythms and drones give notes of their own, and an arpeggiator
  takes a chord apart. They go by a seed, so a song is the same each time.
- **Parameters that move**, by waves in time with the beat and by curves drawn for each scene. They are part of the song,
  and add to whatever a parameter is set to.
- **Music that follows a game**, which says how things are with it: daylight, rain, wind, cold, season, speed, danger. A
  song may have any of them drive a parameter, turn one curve into another, or choose the scene.
- **Sound effects** are songs that end. They render to samples ahead of time, in as many variants as wanted.
- **MIDI files** play as they are, or are made into songs to edit.
- **Soundfonts** are SF2 and SF3, by [TinySoundFont](https://github.com/schellingb/TinySoundFont). An SF2 takes
  no more memory than its file does.
- **Recordings** are WAV, Ogg Vorbis, MP3 and FLAC, read as they play or all at once, by
  [miniaudio](https://miniaud.io), which also opens the sound device.

`//sound` makes samples and nothing else, and `//playback` has the recordings and the device, for those who want them.
The memory is the caller's, and so is the JSON library.

## Use

```starlark
bazel_dep(name = "lvl_sound")
git_override(
    module_name = "lvl_sound",
    commit = "...",
    remote = "https://github.com/briancairl/lvl-sound.git",
)
```

```cpp
lvl::sound::Song song;
status = lvl::sound::create(song, arena, /*note_capacity=*/4096);
status = lvl::sound::from_json(json, song);

lvl::sound::Player player;
status = lvl::sound::open(player, song, &soundfont, arena);
lvl::sound::set_signals(player, signals);  // what is happening in the game, whenever that changes
lvl::sound::render(player, samples);  // adds to interleaved stereo floats, at 44.1 kHz
```

## Try

```bash
bazel run -c opt //tools:render -- --soundfont=$PWD/font.sf2 $PWD/song.mid $PWD/song.wav
```

It renders a song or a MIDI file, and says how much of a processor that took. With a `.json` to write to instead, it
makes a song of the MIDI file.

## Cost

Rendering 30 s with `//tools:render` on one core of an i7-12700K:

| | native | WebAssembly (Node 20) |
|---|---|---|
| 3 oscillators, delay, reverb | 0.4% | 0.7% |
| 8 oscillators in 4-note chords, delay, reverb | 1.9% | 3.1% |
| 8 soundfont instruments in 4-note chords, delay, reverb | 0.7% | 2.1% |
| MIDI file, 16 channels in 4-note chords | 1.0% | 3.5% |

The soundfont was the tests' own, of a single short sine. A real one has several samples to a note, and costs more.
