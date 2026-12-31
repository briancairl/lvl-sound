/**
 * @copyright 2026-present Brian Cairl
 *
 * @file render.cpp
 *
 * Renders a song or a MIDI file to a WAV file, and says how much of a processor playing it would take. Or makes a
 * song of a MIDI file.
 */

// C++ Standard Library
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

// nlohmann
#include <nlohmann/json.hpp>

// LVL
#include "lvl/sound/json.hpp"
#include "lvl/sound/midi_player.hpp"
#include "lvl/sound/player.hpp"

namespace
{
using namespace lvl::sound;

constexpr const char* kUsage =
  "render [options] <song.json|file.mid> <out.wav|out.json>\n"
  "\n"
  "  Renders a song or a MIDI file. A MIDI file and a .json make a song of the MIDI file.\n"
  "\n"
  "  --soundfont=FILE  an .sf2 or .sf3 for soundfont elements and MIDI files\n"
  "  --seconds=N       how much to render of what does not end by itself (30)\n"
  "  --scene=NAME      the scene to play\n"
  "  --signal=NAME:N   what the game says a signal is, from 0 to 1, for each that is not as it begins\n"
  "  --variant=N       which way of playing a one-shot (0)\n";

struct Options
{
  std::string_view in;
  std::string_view out;
  std::string_view soundfont;
  std::string_view scene;
  double seconds = 30.0;
  int variant = 0;
  GameSignals signals = default_game_signals();
};

using Bytes = std::vector<std::byte>;

[[nodiscard]] Status read_file(std::string_view path, Bytes& out)
{
  const std::string name{path};
  std::FILE* const f = std::fopen(name.c_str(), "rb");
  if (f == nullptr)
  {
    return Status::error("cannot open '%s'", name.c_str());
  }
  std::byte chunk[65536];
  for (std::size_t n = 0; (n = std::fread(chunk, 1, sizeof(chunk), f)) > 0;)
  {
    out.insert(out.end(), chunk, chunk + n);
  }
  const bool bad = std::ferror(f) != 0;
  std::fclose(f);
  return bad ? Status::error("cannot read '%s'", name.c_str()) : Status{};
}

[[nodiscard]] Status write_file(std::string_view path, const void* data, std::size_t size)
{
  const std::string name{path};
  std::FILE* const f = std::fopen(name.c_str(), "wb");
  if (f == nullptr)
  {
    return Status::error("cannot open '%s' for writing", name.c_str());
  }
  const bool written = std::fwrite(data, 1, size, f) == size;
  return std::fclose(f) == 0 and written ? Status{} : Status::error("cannot write '%s'", name.c_str());
}

[[nodiscard]] Status write_wav(std::string_view path, const std::vector<float>& sound)
{
  std::vector<std::int16_t> samples(sound.size());
  to_samples(sound, samples);
  const auto bytes = static_cast<std::uint32_t>(samples.size() * 2);
  std::string out;
  const auto put = [&out](std::uint32_t v, int size) {
    for (int i = 0; i < size; ++i)
    {
      out += static_cast<char>(v >> (8 * i) & 0xFFU);
    }
  };
  out += "RIFF";
  put(36 + bytes, 4);
  out += "WAVEfmt ";
  put(16, 4);
  put(1, 2);
  put(2, 2);
  put(kSampleRate, 4);
  put(kSampleRate * 4, 4);
  put(4, 2);
  put(16, 2);
  out += "data";
  put(bytes, 4);
  for (const std::int16_t s : samples)
  {
    put(static_cast<std::uint16_t>(s), 2);
  }
  return write_file(path, out.data(), out.size());
}

[[nodiscard]] bool parse(int argc, char** argv, Options& o)
{
  for (int i = 1; i < argc; ++i)
  {
    const std::string_view arg = argv[i];
    const auto value = [&arg](std::string_view flag, std::string_view& to) {
      if (!arg.starts_with(flag))
      {
        return false;
      }
      to = arg.substr(flag.size());
      return true;
    };
    std::string_view number;
    if (value("--soundfont=", o.soundfont) or value("--scene=", o.scene))
    {
      continue;
    }
    if (value("--seconds=", number))
    {
      o.seconds = std::atof(number.data());
    }
    else if (value("--signal=", number))
    {
      const std::size_t colon = number.find(':');
      const GameSignal signal = find_game_signal(number.substr(0, colon));
      if (colon == std::string_view::npos or signal == GameSignal::_kN)
      {
        return false;
      }
      o.signals[static_cast<std::size_t>(signal)] = static_cast<float>(std::atof(number.data() + colon + 1));
    }
    else if (value("--variant=", number))
    {
      o.variant = std::atoi(number.data());
    }
    else if (!arg.starts_with("--") and o.in.empty())
    {
      o.in = arg;
    }
    else if (!arg.starts_with("--") and o.out.empty())
    {
      o.out = arg;
    }
    else
    {
      return false;
    }
  }
  return !o.in.empty() and !o.out.empty() and o.seconds > 0.0 and o.seconds <= 3600.0 and o.variant >= 0;
}

/// Renders into <code>sound</code> until that is full or the player is finished, as a sound device would ask for it
template <typename P> double render_timed(P& player, std::vector<float>& sound)
{
  constexpr std::size_t kFrames = 512;
  const auto start = std::chrono::steady_clock::now();
  std::size_t at = 0;
  while (at < sound.size() and !finished(player))
  {
    const std::size_t n = std::min(2 * kFrames, sound.size() - at);
    render(player, std::span{sound}.subspan(at, n));
    at += n;
  }
  const std::chrono::duration<double> took = std::chrono::steady_clock::now() - start;
  sound.resize(at);
  return took.count();
}

[[nodiscard]] Status run(const Options& o)
{
  Bytes file;
  if (Status s = read_file(o.in, file); !s.ok())
  {
    return s;
  }
  Bytes memory(std::size_t{64} << 20);
  Arena arena{memory};
  Song song;
  if (Status s = create(song, arena, 1 << 20); !s.ok())
  {
    return s;
  }
  const bool is_midi = file.size() >= 4 and std::memcmp(file.data(), "MThd", 4) == 0;
  MidiFile midi;
  if (is_midi)
  {
    if (Status s = read_midi(midi, file, arena); !s.ok())
    {
      return s;
    }
  }
  else
  {
    const auto* const text = reinterpret_cast<const char*>(file.data());
    const auto j = nlohmann::json::parse(text, text + file.size(), nullptr, false);
    if (j.is_discarded())
    {
      return Status::error("neither a MIDI file nor JSON");
    }
    if (Status s = from_json(j, song); !s.ok())
    {
      return s;
    }
  }
  if (o.out.ends_with(".json"))
  {
    if (is_midi)
    {
      MidiImport report;
      if (Status s = import_midi(song, midi, report); !s.ok())
      {
        return s;
      }
      const std::size_t slash = o.in.find_last_of("/\\");
      const std::string_view stem = o.in.substr(slash == std::string_view::npos ? 0 : slash + 1);
      song.name = stem.substr(0, stem.find_last_of('.'));
      std::printf(
        "%zu notes in %zu elements. Left out: %zu tempo changes, %zu pitch bends, %zu controls, %zu lanes\n",
        report.notes,
        song.element_count,
        report.tempo_changes,
        report.pitch_bends,
        report.controls,
        report.lanes);
    }
    std::string text;
    print(to_json<nlohmann::json>(song), text);
    return write_file(o.out, text.data(), text.size());
  }

  Bytes font_file;
  Bytes font_memory;
  Heap heap;
  Soundfont font;
  if (!o.soundfont.empty())
  {
    if (Status s = read_file(o.soundfont, font_file); !s.ok())
    {
      return s;
    }
    font_memory.resize(font_file.size() * (o.soundfont.ends_with(".sf3") ? 24 : 4) + (std::size_t{16} << 20));
    heap = make_heap(font_memory);
    if (Status s = load(font, font_file, heap); !s.ok())
    {
      return s;
    }
    std::printf(
      "soundfont: %d presets, %zu KiB, %zu while loading\n", preset_count(font), heap.used >> 10, heap.peak >> 10);
  }

  std::vector<float> sound(2 * static_cast<std::size_t>(o.seconds * kSampleRate));
  double took = 0.0;
  std::size_t dropped = 0;
  if (is_midi)
  {
    if (font.font == nullptr)
    {
      return Status::error("a MIDI file needs a --soundfont to be played with");
    }
    MidiPlayer player;
    if (Status s = open(player, midi, font); !s.ok())
    {
      return s;
    }
    player.loop = false;
    took = render_timed(player, sound);
    close(player);
  }
  else
  {
    Player player;
    if (Status s = open(player, song, &font, arena); !s.ok())
    {
      return s;
    }
    set_signals(player, o.signals);
    if (!o.scene.empty())
    {
      const std::size_t scene = find_scene(song, o.scene);
      if (scene == song.scene_count)
      {
        return Status::error("the song has no scene '%s'", Name{o.scene}.c_str());
      }
      queue_scene(player, scene);
    }
    if (song.one_shot)
    {
      set_variant(player, o.variant);
    }
    took = render_timed(player, sound);
    dropped = player.dropped;
    close(player);
  }
  unload(font);

  float peak = 0.0F;
  for (const float s : sound)
  {
    peak = std::max(peak, std::abs(s));
  }
  const double seconds = static_cast<double>(sound.size() / 2) / kSampleRate;
  std::printf(
    "%.2f s in %.1f ms: %.2f%% of a processor, %.0f times as fast as it plays. Peak %.2f, %zu notes dropped\n",
    seconds,
    1e3 * took,
    100.0 * took / std::max(seconds, 1e-9),
    seconds / std::max(took, 1e-9),
    static_cast<double>(peak),
    dropped);
  return write_wav(o.out, sound);
}
}  // namespace

int main(int argc, char** argv)
{
  Options o;
  if (!parse(argc, argv, o))
  {
    std::fputs(kUsage, stderr);
    return 2;
  }
  if (const Status s = run(o); !s.ok())
  {
    std::fprintf(stderr, "render: %s\n", s.message());
    return 1;
  }
  return 0;
}
