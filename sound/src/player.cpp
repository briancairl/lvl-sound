/**
 * @copyright 2026-present Brian Cairl
 *
 * @file player.cpp
 */

// C++ Standard Library
#include <algorithm>
#include <bit>
#include <cmath>
#include <numbers>

// LVL
#include "lvl/sound/assert.hpp"
#include "lvl/sound/denormals.hpp"
#include "lvl/sound/player.hpp"

namespace lvl::sound
{
namespace
{
constexpr float kDt = 1.0F / static_cast<float>(kSampleRate);
constexpr float kTwoPi = 2.0F * std::numbers::pi_v<float>;
/// Below which nothing is heard (-80 dB)
constexpr float kSilence = 1e-4F;
/// Samples of one comb or all-pass of the reverb. A line has six, and is rounded up to a power of two.
constexpr std::uint32_t kReverbPart = 4096;
constexpr std::size_t kReverbLine = 8 * kReverbPart;
constexpr int kSamplerVoices = 48;

/// Part of a block that is all in one scene
struct Window
{
  std::size_t scene = 0;
  double from = 0.0;
  double to = 0.0;
};

/// The block being rendered
struct Span
{
  std::array<Window, 2> windows = {};
  std::size_t count = 0;
  double start = 0.0;
  double samples_per_tick = 1.0;
};

[[nodiscard]] double samples_per_tick(float bpm)
{
  return 60.0 * kSampleRate / (static_cast<double>(std::max(1.0F, bpm)) * kTicksPerBeat);
}

[[nodiscard]] std::uint32_t hash(std::uint32_t a, std::uint32_t b, std::uint32_t c)
{
  std::uint32_t h = a * 0x9E3779B1U ^ (b + 0x7F4A7C15U) * 0x85EBCA77U ^ (c + 0x165667B1U) * 0xC2B2AE3DU;
  h = (h ^ h >> 15) * 0x2C1B3C6DU;
  h = (h ^ h >> 12) * 0x297A2D39U;
  return h ^ h >> 15;
}

/// From 0 to 1
[[nodiscard]] float unit(std::uint32_t h) { return static_cast<float>(h >> 8) / 16777215.0F; }

[[nodiscard]] float next_noise(std::uint32_t& state)
{
  state ^= state << 13;
  state ^= state >> 17;
  state ^= state << 5;
  return 2.0F * unit(state) - 1.0F;
}

[[nodiscard]] float sine(float phase) { return std::sin(kTwoPi * phase); }

/// Rounds off the step that a saw or square makes, which would otherwise be heard as notes that are not there
[[nodiscard]] float poly_blep(float phase, float dt)
{
  if (phase < dt)
  {
    const float t = phase / dt;
    return t + t - t * t - 1.0F;
  }
  if (phase > 1.0F - dt)
  {
    const float t = (phase - 1.0F) / dt;
    return t * t + t + t + 1.0F;
  }
  return 0.0F;
}

enum Shape
{
  kSine,
  kTriangle,
  kSaw,
  kSquare,
  kNoise
};

[[nodiscard]] float oscillate(int shape, float phase, float dt)
{
  switch (shape)
  {
  case kSine:
    return sine(phase);
  case kTriangle:
    return 4.0F * std::abs(phase - 0.5F) - 1.0F;
  case kSaw:
    return 2.0F * phase - 1.0F - poly_blep(phase, dt);
  default: {
    const float half = phase < 0.5F ? phase + 0.5F : phase - 0.5F;
    return 0.6F * ((phase < 0.5F ? 1.0F : -1.0F) + poly_blep(phase, dt) - poly_blep(half, dt));
  }
  }
}

void advance(float& phase, float by)
{
  phase += by;
  phase -= std::floor(phase);
}

struct Gains
{
  float left;
  float right;
};

/// Turns down the side it is panned away from
[[nodiscard]] Gains panned(float gain, float pan)
{
  return {gain * std::min(1.0F, 1.0F - pan), gain * std::min(1.0F, 1.0F + pan)};
}

[[nodiscard]] std::size_t delay_line(const Song& song, const Element& e)
{
  const float seconds = e.params[delay::kBeats] * 60.0F / std::max(1.0F, song.bpm);
  return std::bit_ceil(static_cast<std::size_t>(seconds * static_cast<float>(kSampleRate)) + 2);
}

/// Samples in one of an element's two lines
[[nodiscard]] std::size_t line_size(const Song& song, const Element& e)
{
  switch (e.type)
  {
  case ElementType::kDelay:
    return delay_line(song, e);
  case ElementType::kReverb:
    return kReverbLine;
  default:
    return 0;
  }
}

/// Orders elements so that each follows all it listens to
void sort(Player& player)
{
  const Song& song = *player.song;
  std::size_t done = 0;
  const auto placed = [&](std::size_t e) {
    return std::ranges::count(std::span{player.order}.first(done), static_cast<std::uint8_t>(e)) > 0;
  };
  for (bool progress = true; progress;)
  {
    progress = false;
    for (std::size_t e = 0; e < song.element_count; ++e)
    {
      if (!placed(e) and std::ranges::all_of(song.all_wires(), [&](const Wire& w) {
            return w.to != e or placed(w.from);
          }))
      {
        player.order[done++] = static_cast<std::uint8_t>(e);
        progress = true;
      }
    }
  }
  LVL_SOUND_ASSERT(done == song.element_count, "the wires close a loop");
}

void silence(Player& player)
{
  for (ElementState& s : player.states)
  {
    s.voices = {};
    s.filter = {};
    s.damping = {};
    s.held_count = 0;
    std::ranges::fill(s.lines[0], 0.0F);
    std::ranges::fill(s.lines[1], 0.0F);
    if (s.sampler.font != nullptr)
    {
      silence_all(s.sampler);
    }
  }
}

[[nodiscard]] std::int64_t bar_ticks(const Song& song)
{
  return std::int64_t{std::max(1, song.beats_per_bar)} * kTicksPerBeat;
}

/// The next so many ticks, cut where the scene changes. A one-shot has none past its length.
[[nodiscard]] Span next_span(Player& player, double ticks)
{
  const Song& song = *player.song;
  Span span{.start = player.tick};
  const double from = player.tick;
  const double to = from + ticks;
  const auto add = [&](std::size_t scene, double a, double b) {
    b = song.one_shot ? std::min(b, static_cast<double>(song.length)) : b;
    if (a < b)
    {
      span.windows[span.count++] = {scene, a, b};
    }
  };
  double change = to;
  if (player.queued != player.scene)
  {
    const auto bar = static_cast<double>(bar_ticks(song));
    change = std::min(to, std::ceil(from / bar) * bar);
  }
  add(player.scene, from, change);
  if (change < to)
  {
    player.scene = player.queued;
    add(player.scene, change, to);
  }
  return span;
}

void add_note(Player& player, Signal& out, const Onset& note)
{
  if (out.note_count == out.notes.size())
  {
    ++player.dropped;
    return;
  }
  out.notes[out.note_count++] = note;
}

/// Calls <code>fn(offset, window, step)</code> for each step of a pattern that begins in the block
template <typename Fn> void each_step(const Span& span, float rate, float length, Fn fn)
{
  const auto period = static_cast<std::int64_t>(kTicksPerBeat / std::max(1.0F, std::round(rate)));
  const auto steps = static_cast<std::int64_t>(std::max(1.0F, length));
  for (const Window& w : std::span{span.windows}.first(span.count))
  {
    for (auto k = static_cast<std::int64_t>(std::ceil(w.from / static_cast<double>(period)));; ++k)
    {
      const auto tick = static_cast<double>(k * period);
      if (tick >= w.to)
      {
        break;
      }
      const auto offset = static_cast<std::uint32_t>((tick - span.start) * span.samples_per_tick);
      fn(std::min<std::uint32_t>(offset, kBlockSize - 1), w, static_cast<std::size_t>(k % steps));
    }
  }
}

[[nodiscard]] std::uint8_t scaled_velocity(float velocity)
{
  return static_cast<std::uint8_t>(std::clamp(std::round(velocity), 0.0F, 127.0F));
}

void run_sequencer(Player& player, std::size_t e, const Span& span, Signal& out)
{
  const Song& song = *player.song;
  const Params& p = song.elements[e].params;
  const double step = kTicksPerBeat / static_cast<double>(std::max(1.0F, p[sequencer::kRate]));
  const auto duration =
    static_cast<std::uint32_t>(step * static_cast<double>(p[sequencer::kGate]) * span.samples_per_tick);
  const std::uint8_t velocity = scaled_velocity(127.0F * p[sequencer::kVelocity]);
  each_step(
    span, p[sequencer::kRate], p[sequencer::kLength], [&](std::uint32_t offset, const Window& w, std::size_t at) {
      const Part& part = song.parts[w.scene][e];
      const std::uint8_t mask = part.pattern.steps[at];
      if (part.muted or mask == 0 or velocity == 0)
      {
        return;
      }
      const int pitch = degree_to_pitch(std::countr_zero(mask), static_cast<int>(p[sequencer::kOctave]), song.key);
      add_note(player, out, {offset, duration, static_cast<std::uint8_t>(std::clamp(pitch, 0, 127)), velocity});
    });
}

void run_piano_roll(Player& player, std::size_t e, const Span& span, Signal& out)
{
  const Song& song = *player.song;
  const Params& p = song.elements[e].params;
  const int transpose = static_cast<int>(p[piano_roll::kTranspose]);
  for (const Window& w : std::span{span.windows}.first(span.count))
  {
    const Part& part = song.parts[w.scene][e];
    const auto notes = notes_of(song, w.scene, e);
    if (part.muted or notes.empty())
    {
      continue;
    }
    const std::int64_t length = part.clip.length;
    for (auto loop = static_cast<std::int64_t>(w.from) / length; static_cast<double>(loop * length) < w.to; ++loop)
    {
      const auto base = static_cast<double>(loop * length);
      auto it =
        std::ranges::lower_bound(notes, w.from - base, {}, [](const Note& n) { return static_cast<double>(n.start); });
      for (; it != notes.end() and it->start < length and base + it->start < w.to; ++it)
      {
        const int pitch = it->pitch + transpose;
        const std::uint8_t velocity = scaled_velocity(static_cast<float>(it->velocity) * p[piano_roll::kVelocity]);
        if (pitch < 0 or pitch > 127 or velocity == 0)
        {
          continue;
        }
        const auto offset = static_cast<std::uint32_t>((base + it->start - span.start) * span.samples_per_tick);
        const double duration = std::min(4e9, it->length * span.samples_per_tick);
        add_note(
          player,
          out,
          {std::min<std::uint32_t>(offset, kBlockSize - 1),
           static_cast<std::uint32_t>(duration),
           static_cast<std::uint8_t>(pitch),
           velocity});
      }
    }
  }
}

/// The notes wired into an element, in time order. False if nothing is wired to it.
[[nodiscard]] bool gather_notes(Player& player, std::size_t e, Signal& in)
{
  bool wired = false;
  for (const Wire& w : player.song->all_wires())
  {
    if (w.to == e)
    {
      wired = true;
      const Signal& from = player.signals[w.from];
      for (std::size_t i = 0; i < from.note_count; ++i)
      {
        add_note(player, in, from.notes[i]);
      }
    }
  }
  // Few enough for the simplest of sorts, and which keeps notes of one moment in order
  for (std::size_t i = 1; i < in.note_count; ++i)
  {
    for (std::size_t j = i; j > 0 and in.notes[j].offset < in.notes[j - 1].offset; --j)
    {
      std::swap(in.notes[j], in.notes[j - 1]);
    }
  }
  return wired;
}

void gather_sound(const Player& player, std::size_t e, Signal& out)
{
  for (const Wire& w : player.song->all_wires())
  {
    if (w.to == e)
    {
      const Signal& from = player.signals[w.from];
      for (std::size_t i = 0; i < kBlockSize; ++i)
      {
        out.left[i] += from.left[i];
        out.right[i] += from.right[i];
      }
    }
  }
}

void start_voice(ElementState& s, const Onset& note)
{
  // An idle one, or else the quietest
  Voice& voice = *std::ranges::min_element(
    s.voices, {}, [](const Voice& v) { return v.stage == Voice::Stage::kOff ? -1.0F : v.envelope * v.gain; });
  const float loud = static_cast<float>(note.velocity) / 127.0F;
  voice.stage = Voice::Stage::kAttack;
  voice.pitch = note.pitch;
  voice.remaining = note.duration;
  // Goes on as loud as it was, so that taking one does not click
  voice.envelope = std::min(1.0F, voice.envelope * voice.gain / (loud * loud));
  voice.gain = loud * loud;
  voice.age = 0.0F;
}

void step_envelope(Voice& v, const Params& p)
{
  switch (v.stage)
  {
  case Voice::Stage::kOff:
    return;
  case Voice::Stage::kAttack:
    v.envelope += kDt / p[oscillator::kAttack];
    if (v.envelope >= 1.0F)
    {
      v.envelope = 1.0F;
      v.stage = Voice::Stage::kDecay;
    }
    break;
  case Voice::Stage::kDecay:
    v.envelope = std::max(p[oscillator::kSustain], v.envelope - kDt / p[oscillator::kDecay]);
    break;
  case Voice::Stage::kRelease:
    v.envelope -= kDt / p[oscillator::kRelease];
    if (v.envelope <= 0.0F)
    {
      v.envelope = 0.0F;
      v.stage = Voice::Stage::kOff;
    }
    return;
  }
  if (v.remaining == 0)
  {
    v.stage = Voice::Stage::kRelease;
  }
  else
  {
    --v.remaining;
  }
}

/// An oscillator with nothing wired to it drones on the song's root
void hold_drone(const Song& song, ElementState& s)
{
  Voice& v = s.voices.front();
  if (v.stage == Voice::Stage::kOff or v.stage == Voice::Stage::kRelease)
  {
    v.stage = Voice::Stage::kAttack;
  }
  v.pitch = static_cast<std::uint8_t>(degree_to_pitch(0, 2, song.key));
  v.gain = 0.6F;
  v.remaining = 2 * kBlockSize;
}

void run_oscillator(Player& player, std::size_t e, const Span& span, Signal& out)
{
  const Song& song = *player.song;
  const Params& p = song.elements[e].params;
  ElementState& s = player.states[e];
  Signal in;
  if (!gather_notes(player, e, in) and span.count > 0)
  {
    hold_drone(song, s);
  }
  const int shape = static_cast<int>(std::round(p[oscillator::kShape]));
  const float detune = std::exp2(p[oscillator::kDetune] * 0.25F / 12.0F);
  // From 60 Hz to 15 kHz
  const float cutoff = 60.0F * std::pow(250.0F, p[oscillator::kCutoff]);
  const float smoothing = 1.0F - std::exp(-kTwoPi * cutoff * kDt);
  const Gains gains = panned(0.5F * p[oscillator::kGain], p[oscillator::kPan]);

  // The sweep moves slowly enough to be worked out this often
  constexpr std::size_t kStride = 16;
  std::array<float, std::tuple_size_v<decltype(s.voices)>> hz = {};
  std::size_t next = 0;
  for (std::size_t i = 0; i < kBlockSize; ++i)
  {
    bool started = false;
    for (; next < in.note_count and in.notes[next].offset <= i; ++next)
    {
      start_voice(s, in.notes[next]);
      started = true;
    }
    if (started or i % kStride == 0)
    {
      for (std::size_t v = 0; v < s.voices.size(); ++v)
      {
        const Voice& voice = s.voices[v];
        const float sweep = p[oscillator::kSweep] * std::exp(-voice.age / p[oscillator::kSweepTime]);
        hz[v] = voice.stage == Voice::Stage::kOff
          ? 0.0F
          : pitch_to_hz(static_cast<float>(voice.pitch) + player.transpose + sweep);
      }
    }
    float mix = 0.0F;
    for (std::size_t v = 0; v < s.voices.size(); ++v)
    {
      Voice& voice = s.voices[v];
      if (voice.stage == Voice::Stage::kOff)
      {
        continue;
      }
      step_envelope(voice, p);
      voice.age += kDt;
      const float loud = voice.gain * voice.envelope;
      if (shape == kNoise)
      {
        // Held for part of the note's period, so that its pitch is how coarse it is
        voice.phase[0] += 32.0F * hz[v] * kDt;
        if (voice.phase[0] >= 1.0F)
        {
          voice.phase[0] -= std::floor(voice.phase[0]);
          voice.noise = next_noise(s.noise);
        }
        mix += loud * voice.noise;
        continue;
      }
      const float a = std::min(0.45F, hz[v] * detune * kDt);
      const float b = std::min(0.45F, hz[v] / detune * kDt);
      mix += loud * 0.5F * (oscillate(shape, voice.phase[0], a) + oscillate(shape, voice.phase[1], b));
      advance(voice.phase[0], a);
      advance(voice.phase[1], b);
    }
    s.filter[0] += smoothing * (mix - s.filter[0]);
    s.filter[1] += smoothing * (s.filter[0] - s.filter[1]);
    out.left[i] = gains.left * s.filter[1];
    out.right[i] = gains.right * s.filter[1];
  }
}

void run_soundfont(Player& player, std::size_t e, Signal& out)
{
  const Params& p = player.song->elements[e].params;
  ElementState& s = player.states[e];
  if (s.sampler.font == nullptr)
  {
    return;
  }
  const int bank = static_cast<int>(p[soundfont::kBank]);
  const int program = static_cast<int>(p[soundfont::kProgram]);
  if (bank != s.bank or program != s.program)
  {
    s.bank = bank;
    s.program = program;
    set_program(s.sampler, 0, bank, program);
  }
  set_tuning(s.sampler, 0, player.transpose);

  Signal in;
  (void)gather_notes(player, e, in);
  std::array<float, 2 * kBlockSize> mix = {};
  std::size_t next = 0;
  for (std::uint32_t at = 0; at < kBlockSize;)
  {
    for (std::size_t h = 0; h < s.held_count;)
    {
      if (s.held[h].duration == 0)
      {
        note_off(s.sampler, 0, s.held[h].pitch);
        s.held[h] = s.held[--s.held_count];
      }
      else
      {
        ++h;
      }
    }
    for (; next < in.note_count and in.notes[next].offset <= at; ++next)
    {
      if (s.held_count == s.held.size())
      {
        note_off(s.sampler, 0, s.held.front().pitch);
        s.held.front() = s.held[--s.held_count];
      }
      note_on(s.sampler, 0, in.notes[next].pitch, in.notes[next].velocity);
      s.held[s.held_count] = in.notes[next];
      s.held[s.held_count].duration = std::max(1U, in.notes[next].duration);
      ++s.held_count;
    }
    // Up to where something next begins or ends
    std::uint32_t until = next < in.note_count ? in.notes[next].offset : static_cast<std::uint32_t>(kBlockSize);
    for (const Onset& h : std::span{s.held}.first(s.held_count))
    {
      until = std::min(until, at + std::min<std::uint32_t>(h.duration, kBlockSize));
    }
    render(s.sampler, mix.data() + std::size_t{2} * at, static_cast<int>(until - at));
    for (Onset& h : std::span{s.held}.first(s.held_count))
    {
      h.duration -= until - at;
    }
    at = until;
  }
  const Gains gains = panned(p[soundfont::kGain], p[soundfont::kPan]);
  for (std::size_t i = 0; i < kBlockSize; ++i)
  {
    out.left[i] = gains.left * mix[2 * i];
    out.right[i] = gains.right * mix[2 * i + 1];
  }
}

/// Voice i is row i, and only its age and phase are used
void run_drums(Player& player, std::size_t e, const Span& span, Signal& out)
{
  const Song& song = *player.song;
  const Params& p = song.elements[e].params;
  ElementState& s = player.states[e];
  const float tone = p[drums::kTone] * std::exp2(player.transpose / 12.0F);
  const float decay = p[drums::kDecay];
  const float root = pitch_to_hz(static_cast<float>(degree_to_pitch(0, 4, song.key)));

  std::array<std::uint8_t, kBlockSize> hits = {};
  each_step(span, p[drums::kRate], p[drums::kLength], [&](std::uint32_t offset, const Window& w, std::size_t step) {
    const Part& part = song.parts[w.scene][e];
    hits[offset] = part.muted ? std::uint8_t{0} : part.pattern.steps[step];
  });
  constexpr std::size_t kRows = 4;
  for (std::size_t i = 0; i < kBlockSize; ++i)
  {
    float mix = 0.0F;
    for (std::size_t row = 0; row < kRows; ++row)
    {
      Voice& voice = s.voices[row];
      if (((hits[i] >> row) & 1U) != 0)
      {
        voice = Voice{.stage = Voice::Stage::kDecay};
      }
      if (voice.stage == Voice::Stage::kOff)
      {
        continue;
      }
      const float t = voice.age;
      const auto fall = [t, decay](float seconds) { return std::exp(-t / (seconds * decay)); };
      float level = 0.0F;
      switch (row)
      {
      case 0:  // kick: a sine falling from a click to a thump
        level = fall(0.12F);
        mix += 1.2F * level * sine(voice.phase[0]);
        advance(voice.phase[0], tone * (48.0F + 140.0F * std::exp(-t / 0.025F)) * kDt);
        break;
      case 1:  // snare: noise over a short tone
        level = fall(0.07F);
        mix += level * (0.55F * next_noise(s.noise) + 0.4F * sine(voice.phase[0]));
        advance(voice.phase[0], tone * 190.0F * kDt);
        break;
      case 2: {  // hat: noise with its lows taken away
        level = fall(0.025F);
        const float noise = next_noise(s.noise);
        s.filter[0] += 0.55F * (noise - s.filter[0]);
        mix += 0.5F * level * (noise - s.filter[0]);
        break;
      }
      default:  // zap: a square diving onto the root
        level = fall(0.09F);
        mix += 0.4F * level * oscillate(kSquare, voice.phase[0], 0.01F);
        advance(voice.phase[0], tone * root * (1.0F + 3.0F * std::exp(-t / 0.02F)) * kDt);
        break;
      }
      voice.age += kDt;
      if (level < 1e-3F)
      {
        voice.stage = Voice::Stage::kOff;
      }
    }
    out.left[i] = out.right[i] = p[drums::kGain] * mix;
  }
}

void run_delay(Player& player, std::size_t e, Signal& out)
{
  const Params& p = player.song->elements[e].params;
  ElementState& s = player.states[e];
  const auto size = static_cast<std::uint32_t>(s.lines[0].size());
  const float seconds = p[delay::kBeats] * 60.0F / std::max(1.0F, player.bpm);
  const auto distance = static_cast<std::uint32_t>(
    std::clamp(seconds * static_cast<float>(kSampleRate), 1.0F, static_cast<float>(size - 1)));
  const float mix = p[delay::kMix];
  for (std::size_t i = 0; i < kBlockSize; ++i, ++s.write)
  {
    for (std::size_t c = 0; c < 2; ++c)
    {
      float& sample = c == 0 ? out.left[i] : out.right[i];
      const float echo = s.lines[c][(s.write - distance) & (size - 1)];
      s.lines[c][s.write & (size - 1)] = sample + p[delay::kFeedback] * echo;
      sample = (1.0F - 0.5F * mix) * sample + mix * echo;
    }
  }
}

/// Four combs side by side into two all-passes in a row, as Schroeder's. The right ear's are a little longer.
void run_reverb(Player& player, std::size_t e, Signal& out)
{
  constexpr std::array<std::uint32_t, 4> kCombs{1687, 1601, 2053, 2251};
  constexpr std::array<std::uint32_t, 2> kAllPasses{347, 113};
  constexpr std::uint32_t kSpread = 23;

  const Params& p = player.song->elements[e].params;
  ElementState& s = player.states[e];
  const float feedback = 0.72F + 0.24F * p[reverb::kSize];
  const float damping = 0.7F * p[reverb::kDamping];
  const float mix = p[reverb::kMix];
  for (std::size_t i = 0; i < kBlockSize; ++i, ++s.write)
  {
    for (std::uint32_t c = 0; c < 2; ++c)
    {
      float& sample = c == 0 ? out.left[i] : out.right[i];
      const auto at = [&](std::uint32_t part, std::uint32_t age) -> float& {
        return s.lines[c][part * kReverbPart + ((s.write - age) & (kReverbPart - 1))];
      };
      float wet = 0.0F;
      for (std::uint32_t k = 0; k < kCombs.size(); ++k)
      {
        const float echo = at(k, kCombs[k] + c * kSpread);
        float& damped = s.damping[c][k];
        damped = echo + damping * (damped - echo);
        at(k, 0) = sample + feedback * damped;
        wet += 0.25F * echo;
      }
      for (std::uint32_t k = 0; k < kAllPasses.size(); ++k)
      {
        const auto part = static_cast<std::uint32_t>(kCombs.size()) + k;
        const float echo = at(part, kAllPasses[k] + c * kSpread);
        const float in = wet + 0.5F * echo;
        at(part, 0) = in;
        wet = echo - 0.5F * in;
      }
      sample = (1.0F - 0.6F * mix) * sample + mix * wet;
    }
  }
}

void run_speaker(Player& player, std::size_t e, Signal& out)
{
  const Params& p = player.song->elements[e].params;
  const Gains gains = panned(1.4F * p[speaker::kGain], p[speaker::kPan]);
  for (std::size_t i = 0; i < kBlockSize; ++i)
  {
    out.left[i] = std::tanh(gains.left * out.left[i]);
    out.right[i] = std::tanh(gains.right * out.right[i]);
  }
}

void render_block(Player& player)
{
  const Song& song = *player.song;
  const double per_tick = samples_per_tick(player.bpm);
  const double ticks = static_cast<double>(kBlockSize) / per_tick;
  Span span = next_span(player, ticks);
  span.samples_per_tick = per_tick;
  player.block = {};
  float peak = 0.0F;
  for (const std::uint8_t e : std::span{player.order}.first(song.element_count))
  {
    Signal& out = player.signals[e];
    out = Signal{};
    switch (song.elements[e].type)
    {
    case ElementType::kSequencer:
      run_sequencer(player, e, span, out);
      break;
    case ElementType::kPianoRoll:
      run_piano_roll(player, e, span, out);
      break;
    case ElementType::kDrums:
      run_drums(player, e, span, out);
      break;
    case ElementType::kOscillator:
      run_oscillator(player, e, span, out);
      break;
    case ElementType::kSoundfont:
      run_soundfont(player, e, out);
      break;
    case ElementType::kDelay:
      gather_sound(player, e, out);
      run_delay(player, e, out);
      break;
    case ElementType::kReverb:
      gather_sound(player, e, out);
      run_reverb(player, e, out);
      break;
    case ElementType::kSpeaker:
      gather_sound(player, e, out);
      run_speaker(player, e, out);
      break;
    case ElementType::_kN:
      break;
    }
    // What gives notes, and the drums, are muted by playing none, so that what they have begun rings out
    if (
      song.parts[player.scene][e].muted and describe(song.elements[e].type).output != SignalKind::kNotes and
      song.elements[e].type != ElementType::kDrums)
    {
      out.left = {};
      out.right = {};
    }
    if (song.elements[e].type == ElementType::kSpeaker)
    {
      for (std::size_t i = 0; i < kBlockSize; ++i)
      {
        player.block[2 * i] += player.level * out.left[i];
        player.block[2 * i + 1] += player.level * out.right[i];
      }
    }
  }
  for (const float s : player.block)
  {
    peak = std::max(peak, std::abs(s));
  }
  player.silence = peak < kSilence ? player.silence + kBlockSize : 0;
  player.tick += ticks;
  player.taken = 0;
}
}  // namespace

std::size_t player_bytes(const Song& song)
{
  constexpr std::size_t kSlack = 64;
  std::size_t bytes = song.element_count * (sizeof(ElementState) + sizeof(Signal)) + 2 * kSlack;
  for (const Element& e : song.all_elements())
  {
    bytes += 2 * line_size(song, e) * sizeof(float);
  }
  return bytes;
}

Status open(Player& player, const Song& song, const Soundfont* font, Arena& arena)
{
  player = Player{.song = &song, .bpm = song.bpm};
  if (!allocate(arena, song.element_count, player.states) or !allocate(arena, song.element_count, player.signals))
  {
    return Status::error("no memory to play '%s'", song.name.c_str());
  }
  for (std::size_t e = 0; e < song.element_count; ++e)
  {
    const Element& element = song.elements[e];
    ElementState& s = player.states[e];
    const std::size_t line = line_size(song, element);
    if (!allocate(arena, line, s.lines[0]) or !allocate(arena, line, s.lines[1]))
    {
      close(player);
      return Status::error("no memory for the echoes of '%s'", element.name.c_str());
    }
    player.longest_echo = std::max(
      player.longest_echo,
      element.type == ElementType::kDelay ? line
        : line == 0                       ? std::size_t{0}
                                          : std::size_t{kReverbPart});
    if (element.type == ElementType::kSoundfont and font != nullptr and font->font != nullptr)
    {
      if (Status status = open(s.sampler, *font, 1, kSamplerVoices); !status.ok())
      {
        close(player);
        return status;
      }
    }
  }
  sort(player);
  set_variant(player, 0);
  return {};
}

void close(Player& player)
{
  for (ElementState& s : player.states)
  {
    close(s.sampler);
  }
  player = Player{};
}

void render(Player& player, std::span<float> out, float gain)
{
  const FlushDenormals flush;
  player.skipping = false;
  for (std::size_t frames = out.size() / 2, at = 0; at < frames;)
  {
    if (player.taken == kBlockSize)
    {
      render_block(player);
    }
    const std::size_t n = std::min(frames - at, kBlockSize - player.taken);
    for (std::size_t i = 0; i < 2 * n; ++i)
    {
      out[2 * at + i] += gain * player.block[2 * player.taken + i];
    }
    player.taken += n;
    at += n;
  }
}

void skip(Player& player, std::size_t frames)
{
  if (!player.skipping)
  {
    silence(player);
    player.skipping = true;
  }
  // What is left of the block has been counted already
  const std::size_t left = std::min(frames, kBlockSize - player.taken);
  player.taken = kBlockSize;
  player.silence += frames;
  const double from = player.tick;
  player.tick += static_cast<double>(frames - left) / samples_per_tick(player.bpm);
  const auto bar = static_cast<double>(bar_ticks(*player.song));
  if (std::ceil(from / bar) * bar < player.tick)
  {
    player.scene = player.queued;
  }
}

void rewind(Player& player)
{
  silence(player);
  player.tick = 0.0;
  player.taken = kBlockSize;
  player.silence = 0;
  for (ElementState& s : player.states)
  {
    s.write = 0;
  }
}

void queue_scene(Player& player, std::size_t scene)
{
  LVL_SOUND_ASSERT(scene < player.song->scene_count, "no such scene");
  player.queued = scene;
}

void set_variant(Player& player, int variant)
{
  const Song& song = *player.song;
  rewind(player);
  const auto v = static_cast<std::uint32_t>(variant);
  player.transpose = variant == 0 ? 0.0F : song.vary_pitch * (2.0F * unit(hash(song.seed, v, 0)) - 1.0F);
  player.level = variant == 0 ? 1.0F : 1.0F - song.vary_level * unit(hash(song.seed, v, 1));
  for (std::size_t e = 0; e < player.states.size(); ++e)
  {
    // Zero is the one state that this noise never leaves
    player.states[e].noise = hash(song.seed, v, static_cast<std::uint32_t>(e) + 2) | 1U;
  }
}

bool finished(const Player& player)
{
  return player.song->one_shot and player.tick >= static_cast<double>(player.song->length) and
    player.silence > player.longest_echo + kSampleRate / 20;
}

std::size_t render_one_shot(Player& player, int variant, std::span<float> out)
{
  LVL_SOUND_ASSERT(player.song->one_shot, "the song has no end");
  set_variant(player, variant);
  const std::size_t frames = out.size() / 2;
  std::ranges::fill(out, 0.0F);
  std::size_t at = 0;
  while (at < frames and !finished(player))
  {
    const std::size_t n = std::min(frames - at, kBlockSize);
    render(player, out.subspan(2 * at, 2 * n));
    at += n;
  }
  // The silence it took to be sure is not part of it
  while (at > 0 and std::abs(out[2 * at - 1]) < kSilence and std::abs(out[2 * at - 2]) < kSilence)
  {
    --at;
  }
  return at;
}

double beats(const Player& player) { return player.tick / kTicksPerBeat; }

void to_samples(std::span<const float> in, std::span<std::int16_t> out)
{
  LVL_SOUND_ASSERT(in.size() == out.size(), "as many samples in as out");
  std::ranges::transform(in, out.begin(), [](float s) {
    return static_cast<std::int16_t>(std::lround(std::clamp(s, -1.0F, 1.0F) * 32767.0F));
  });
}

}  // namespace lvl::sound
