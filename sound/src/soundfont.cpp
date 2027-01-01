/**
 * @copyright 2026-present Brian Cairl
 *
 * @file soundfont.cpp
 */

// C++ Standard Library
#include <algorithm>
#include <climits>
#include <cstdint>
#include <cstring>
#include <math.h>
#include <stdlib.h>
#include <string.h>

// LVL
#include "lvl/sound/assert.hpp"
#include "lvl/sound/soundfont.hpp"

namespace
{
/// Where the libraries below allocate from on this thread. Null except while a font or a sampler is being opened or
/// closed, so that allocating at any other time is noticed.
thread_local lvl::sound::Heap* CurrentHeap = nullptr;
thread_local bool RanOut = false;

class UseHeap
{
public:
  explicit UseHeap(lvl::sound::Heap& heap)
  {
    CurrentHeap = &heap;
    RanOut = false;
  }
  ~UseHeap() { CurrentHeap = nullptr; }
  UseHeap(const UseHeap&) = delete;
  UseHeap& operator=(const UseHeap&) = delete;
};

void* font_resize(void* p, std::size_t size)
{
  LVL_SOUND_ASSERT(CurrentHeap != nullptr, "allocation while playing");
  void* const out = lvl::sound::heap_resize(*CurrentHeap, p, size);
  RanOut = RanOut or out == nullptr;
  return out;
}

void* font_allocate(std::size_t size) { return font_resize(nullptr, size); }

void font_free(void* p)
{
  if (p != nullptr)
  {
    LVL_SOUND_ASSERT(CurrentHeap != nullptr, "free while playing");
    lvl::sound::heap_free(*CurrentHeap, p);
  }
}
}  // namespace

// Whoever uses this library may well have an stb_vorbis of its own, so this one goes by other names
#define stb_vorbis lvl_sound_stb_vorbis
#define stb_vorbis_close lvl_sound_stb_vorbis_close
#define stb_vorbis_comment lvl_sound_stb_vorbis_comment
#define stb_vorbis_decode_filename lvl_sound_stb_vorbis_decode_filename
#define stb_vorbis_decode_frame_pushdata lvl_sound_stb_vorbis_decode_frame_pushdata
#define stb_vorbis_decode_memory lvl_sound_stb_vorbis_decode_memory
#define stb_vorbis_flush_pushdata lvl_sound_stb_vorbis_flush_pushdata
#define stb_vorbis_get_comment lvl_sound_stb_vorbis_get_comment
#define stb_vorbis_get_error lvl_sound_stb_vorbis_get_error
#define stb_vorbis_get_file_offset lvl_sound_stb_vorbis_get_file_offset
#define stb_vorbis_get_frame_float lvl_sound_stb_vorbis_get_frame_float
#define stb_vorbis_get_frame_short lvl_sound_stb_vorbis_get_frame_short
#define stb_vorbis_get_frame_short_interleaved lvl_sound_stb_vorbis_get_frame_short_interleaved
#define stb_vorbis_get_info lvl_sound_stb_vorbis_get_info
#define stb_vorbis_get_sample_offset lvl_sound_stb_vorbis_get_sample_offset
#define stb_vorbis_get_samples_float lvl_sound_stb_vorbis_get_samples_float
#define stb_vorbis_get_samples_float_interleaved lvl_sound_stb_vorbis_get_samples_float_interleaved
#define stb_vorbis_get_samples_short lvl_sound_stb_vorbis_get_samples_short
#define stb_vorbis_get_samples_short_interleaved lvl_sound_stb_vorbis_get_samples_short_interleaved
#define stb_vorbis_info lvl_sound_stb_vorbis_info
#define stb_vorbis_open_file lvl_sound_stb_vorbis_open_file
#define stb_vorbis_open_file_section lvl_sound_stb_vorbis_open_file_section
#define stb_vorbis_open_filename lvl_sound_stb_vorbis_open_filename
#define stb_vorbis_open_memory lvl_sound_stb_vorbis_open_memory
#define stb_vorbis_open_pushdata lvl_sound_stb_vorbis_open_pushdata
#define stb_vorbis_seek lvl_sound_stb_vorbis_seek
#define stb_vorbis_seek_frame lvl_sound_stb_vorbis_seek_frame
#define stb_vorbis_seek_start lvl_sound_stb_vorbis_seek_start
#define stb_vorbis_stream_length_in_samples lvl_sound_stb_vorbis_stream_length_in_samples
#define stb_vorbis_stream_length_in_seconds lvl_sound_stb_vorbis_stream_length_in_seconds
#define stb_vorbis_alloc lvl_sound_stb_vorbis_alloc

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wall"
#pragma GCC diagnostic ignored "-Wextra"
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-value"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wunused-parameter"

#define STB_VORBIS_NO_STDIO
#define STB_VORBIS_NO_PUSHDATA_API
#define malloc(n) font_allocate(n)
#define realloc(p, n) font_resize(p, n)
#define free(p) font_free(p)
#include "stb_vorbis.c"
#undef malloc
#undef realloc
#undef free
// Which it leaves defined
#undef L
#undef C
#undef R

#define TSF_MALLOC font_allocate
#define TSF_REALLOC font_resize
#define TSF_FREE font_free
#define TSF_NO_STDIO
#define TSF_STATIC
#define TSF_IMPLEMENTATION
#include "tsf.h"

#pragma GCC diagnostic pop

namespace lvl::sound
{
namespace
{
using Bytes = std::span<const std::byte>;

[[nodiscard]] std::uint32_t u16(Bytes b, std::size_t at)
{
  return std::to_integer<std::uint32_t>(b[at]) | std::to_integer<std::uint32_t>(b[at + 1]) << 8;
}
[[nodiscard]] std::uint32_t u32(Bytes b, std::size_t at) { return u16(b, at) | u16(b, at + 2) << 16; }

[[nodiscard]] bool is(Bytes b, std::size_t at, const char* id) { return std::memcmp(b.data() + at, id, 4) == 0; }

/// Calls <code>fn(id, contents)</code> for each chunk. False if one is cut short.
template <typename Fn> [[nodiscard]] bool each_chunk(Bytes b, Fn fn)
{
  for (std::size_t at = 0; at + 8 <= b.size();)
  {
    const std::size_t size = u32(b, at + 4);
    if (size > b.size() - at - 8)
    {
      return false;
    }
    fn(at, b.subspan(at + 8, size));
    at += 8 + size;
    // An odd one should be padded, but not all are. No chunk's name begins with a zero.
    at += (size & 1U) != 0 and at < b.size() and b[at] == std::byte{0} ? 1 : 0;
  }
  return true;
}

/// A table of the font's, of records which each name the first of their run in the next table
struct Table
{
  const char* id;
  std::size_t record;
  Bytes bytes = {};

  [[nodiscard]] std::size_t count() const { return bytes.size() / record; }
};

/// Whether each record's run starts no earlier than the last one's, and ends within <code>next</code>
[[nodiscard]] bool runs_fit(const Table& table, std::size_t field, const Table& next)
{
  std::uint32_t last = 0;
  for (std::size_t i = 0; i < table.count(); ++i)
  {
    const std::uint32_t first = u16(table.bytes, i * table.record + field);
    if (first < last or first >= next.count())
    {
      return false;
    }
    last = first;
  }
  return true;
}

/// Whether every generator <code>oper</code> names a record of <code>target</code>, whose last is only its end
[[nodiscard]] bool names_fit(const Table& generators, std::uint32_t oper, const Table& target)
{
  for (std::size_t i = 0; i < generators.count(); ++i)
  {
    if (u16(generators.bytes, i * 4) == oper and u16(generators.bytes, i * 4 + 2) + 1 >= target.count())
    {
      return false;
    }
  }
  return true;
}

/// Whether the compressed samples, if there are any, are all within the <code>size</code> bytes there are of them.
/// Plain ones cannot be told apart from what is around them once some are compressed, but for the table's end.
[[nodiscard]] bool samples_fit(const Table& headers, std::size_t size)
{
  constexpr std::uint32_t kCompressed = 0x30;
  std::size_t compressed = 0;
  bool fit = true;
  for (std::size_t i = 0; i < headers.count(); ++i)
  {
    const std::size_t at = i * headers.record;
    const std::uint32_t start = u32(headers.bytes, at + 20);
    const std::uint32_t end = u32(headers.bytes, at + 24);
    if ((u16(headers.bytes, at + 44) & kCompressed) != 0)
    {
      ++compressed;
      fit = fit and start <= end and end <= size;
    }
    else if (compressed != 0)
    {
      fit = fit and i + 1 == headers.count() and start == 0;
    }
  }
  return fit and (compressed == 0 or compressed + 1 >= headers.count());
}

/// TinySoundFont follows a font's indices wherever they lead, so they are looked at first
Status check(Bytes file, std::size_t& samples_end)
{
  if (file.size() < 12 or !is(file, 0, "RIFF") or !is(file, 8, "sfbk"))
  {
    return Status::error("not a soundfont");
  }
  Table phdr{"phdr", 38}, pbag{"pbag", 4}, pmod{"pmod", 10}, pgen{"pgen", 4}, inst{"inst", 22}, ibag{"ibag", 4},
    imod{"imod", 10}, igen{"igen", 4}, shdr{"shdr", 46};
  Table* const tables[] = {&phdr, &pbag, &pmod, &pgen, &inst, &ibag, &imod, &igen, &shdr};
  bool whole = true;
  std::size_t sampled = 0;
  whole = each_chunk(
            file.subspan(12),
            [&](std::size_t at, Bytes list) {
              if (!is(file, 12 + at, "LIST") or list.size() < 4)
              {
                return;
              }
              const bool parts = each_chunk(list.subspan(4), [&](std::size_t in_list, Bytes chunk) {
                const std::size_t id = 4 + in_list;
                if (
                  sampled == 0 and is(list, 0, "sdta") and (is(list, id, "smpl") or is(list, id, "smpo")) and
                  chunk.size() >= 2)
                {
                  sampled = chunk.size();
                  samples_end = static_cast<std::size_t>(chunk.data() - file.data()) + chunk.size();
                }
                for (Table* const t : tables)
                {
                  if (is(list, 0, "pdta") and is(list, id, t->id) and chunk.size() % t->record == 0)
                  {
                    t->bytes = chunk;
                  }
                }
              });
              whole = whole and parts;
            }) and
    whole;
  if (!whole)
  {
    return Status::error("the soundfont is cut short");
  }
  if (sampled == 0)
  {
    return Status::error("the soundfont has no samples");
  }
  for (const Table* const t : tables)
  {
    if (t->count() == 0)
    {
      return Status::error("the soundfont has no '%s' table", t->id);
    }
  }
  constexpr std::uint32_t kInstrument = 41;
  constexpr std::uint32_t kSample = 53;
  if (
    !runs_fit(phdr, 24, pbag) or !runs_fit(pbag, 0, pgen) or !runs_fit(inst, 20, ibag) or !runs_fit(ibag, 0, igen) or
    !names_fit(pgen, kInstrument, inst) or !names_fit(igen, kSample, shdr) or !samples_fit(shdr, sampled))
  {
    return Status::error("the soundfont is damaged: its tables do not fit each other");
  }
  return {};
}

/// What TinySoundFont reads a file through. It takes no account of the byte that evens out an odd number of samples, as
/// compressed ones may well have, so that is passed over for it.
struct FileStream
{
  Bytes file;
  std::size_t samples_end = 0;
  std::size_t at = 0;

  [[nodiscard]] bool take(void* out, std::size_t size)
  {
    if (at == samples_end and at < file.size() and file[at] == std::byte{0})
    {
      ++at;
    }
    if (size > file.size() - at)
    {
      return false;
    }
    if (out != nullptr)
    {
      std::memcpy(out, file.data() + at, size);
    }
    at += size;
    return true;
  }

  /// The next of it where it is, if that will do for 16-bit samples
  [[nodiscard]] const void* borrow(std::size_t size)
  {
    const std::byte* const here = file.data() + at;
    const bool aligned = reinterpret_cast<std::uintptr_t>(here) % alignof(short) == 0;
    return aligned and take(nullptr, size) ? here : nullptr;
  }
};

[[nodiscard]] Status out_of_memory(const char* what, const Heap& heap)
{
  return Status::error("out of memory for %s, with %zu KiB in use", what, heap.used / 1024);
}
}  // namespace

Status load(Soundfont& font, std::span<const std::byte> file, Heap& heap)
{
  if (file.size() > INT_MAX)
  {
    return Status::error("the soundfont is over 2 GiB");
  }
  FileStream stream{.file = file};
  if (Status s = check(file, stream.samples_end); !s.ok())
  {
    return s;
  }
  const UseHeap use{heap};
  tsf_stream callbacks{
    &stream,
    [](void* s, void* out, unsigned size) { return static_cast<FileStream*>(s)->take(out, size) ? 1 : 0; },
    [](void* s, unsigned size) { return static_cast<FileStream*>(s)->take(nullptr, size) ? 1 : 0; },
    [](void* s, unsigned size) { return static_cast<FileStream*>(s)->borrow(size); }};
  font = {tsf_load(&callbacks), &heap};
  if (font.font == nullptr)
  {
    return RanOut ? out_of_memory("the soundfont", heap) : Status::error("the soundfont cannot be read");
  }
  tsf_set_output(font.font, TSF_STEREO_INTERLEAVED, kSampleRate);
  return {};
}

void unload(Soundfont& font)
{
  if (font.font != nullptr)
  {
    const UseHeap use{*font.heap};
    tsf_close(font.font);
  }
  font = {};
}

int preset_count(const Soundfont& font) { return tsf_get_presetcount(font.font); }

const char* preset_name(const Soundfont& font, int preset)
{
  const char* const name = tsf_get_presetname(font.font, preset);
  return name == nullptr ? "" : name;
}

const char* preset_name(const Soundfont& font, int bank, int program)
{
  const char* const name = tsf_bank_get_presetname(font.font, bank, program);
  return name == nullptr ? "" : name;
}

Status open(Sampler& sampler, const Soundfont& font, int channels, int voices)
{
  LVL_SOUND_ASSERT(channels > 0 and voices > 0, "a sampler plays something");
  const UseHeap use{*font.heap};
  sampler = {tsf_copy(font.font), font.heap, channels};
  // Voices and channels would otherwise be allocated by the first note that needs them
  if (
    sampler.font == nullptr or tsf_set_max_voices(sampler.font, voices) == 0 or
    tsf_channel_set_pan(sampler.font, channels - 1, 0.5F) == 0)
  {
    tsf_close(sampler.font);
    sampler = {};
    return out_of_memory("a sampler", *font.heap);
  }
  return {};
}

void close(Sampler& sampler)
{
  if (sampler.font != nullptr)
  {
    const UseHeap use{*sampler.heap};
    tsf_close(sampler.font);
  }
  sampler = {};
}

bool set_program(Sampler& sampler, int channel, int bank, int program)
{
  // Another drum kit is nearer to a missing one than any instrument is
  return tsf_channel_set_bank_preset(sampler.font, channel, bank, program) != 0 or
    (bank == kDrumBank ? tsf_channel_set_bank_preset(sampler.font, channel, bank, 0) != 0
                       : tsf_channel_set_bank_preset(sampler.font, channel, 0, program) != 0);
}

bool midi_program(Sampler& sampler, int channel, int program)
{
  return tsf_channel_set_presetnumber(sampler.font, channel, program, channel == kMidiDrumChannel ? 1 : 0) != 0;
}

void midi_control(Sampler& sampler, int channel, int controller, int value)
{
  tsf_channel_midi_control(sampler.font, channel, controller, value);
}

void set_pitch_bend(Sampler& sampler, int channel, int value)
{
  tsf_channel_set_pitchwheel(sampler.font, channel, value);
}

void set_tuning(Sampler& sampler, int channel, float semitones)
{
  tsf_channel_set_tuning(sampler.font, channel, semitones);
}

void note_on(Sampler& sampler, int channel, int pitch, int velocity)
{
  tsf_channel_note_on(sampler.font, channel, pitch, static_cast<float>(velocity) / 127.0F);
}

void note_off(Sampler& sampler, int channel, int pitch) { tsf_channel_note_off(sampler.font, channel, pitch); }

void release_all(Sampler& sampler) { tsf_note_off_all(sampler.font); }

void silence_all(Sampler& sampler)
{
  for (int c = 0; c < sampler.channels; ++c)
  {
    tsf_channel_sounds_off_all(sampler.font, c);
  }
}

void reset_controllers(Sampler& sampler)
{
  constexpr int kResetAll = 121;
  for (int c = 0; c < sampler.channels; ++c)
  {
    tsf_channel_set_sustain(sampler.font, c, 0);
    tsf_channel_set_pitchwheel(sampler.font, c, 8192);
    tsf_channel_midi_control(sampler.font, c, kResetAll, 0);
  }
}

int active_voices(const Sampler& sampler) { return tsf_active_voice_count(sampler.font); }

void render(Sampler& sampler, float* out, int frames) { tsf_render_float(sampler.font, out, frames, 1); }

}  // namespace lvl::sound
