# lvl-sound

Songs, sound effects, MIDI files and soundfonts, synthesized as they play. A C++20 library shared by the
[lvl](https://github.com/briancairl/lvl) editor, where songs are made, and the games that play them.

- **Songs** are elements wired together: sequencers, piano rolls and drums into oscillators and soundfont instruments,
  through delays and reverbs, to a speaker. Each has up to eight scenes, which change on the bar.
- **Sound effects** are songs that end. They render to samples ahead of time, in as many variants as wanted.
- **MIDI files** play as they are, or are made into songs to edit.
- **Soundfonts** are SF2 and SF3, by [TinySoundFont](https://github.com/schellingb/TinySoundFont).

It makes samples and nothing else: opening a sound device is up to whoever uses it, and so are the memory and the JSON
library.
