/**
 * @copyright 2026-present Brian Cairl
 *
 * @file element.cpp
 */

// C++ Standard Library
#include <algorithm>
#include <cmath>

// LVL
#include "lvl/sound/assert.hpp"
#include "lvl/sound/element.hpp"

namespace lvl::sound
{
namespace
{
constexpr ParamDesc kSequencerParams[] = {
  {"rate", 1.0F, 4.0F, 2.0F, 1.0F},
  {"octave", 1.0F, 6.0F, 3.0F, 1.0F},
  {"gate", 0.1F, 1.0F, 0.6F, 0.1F},
  {"length", 1.0F, 32.0F, 16.0F, 1.0F},
  {"velocity", 0.0F, 1.0F, 0.8F, 0.05F}};

constexpr ParamDesc kPianoRollParams[] = {
  {"transpose", -24.0F, 24.0F, 0.0F, 1.0F},
  {"velocity", 0.0F, 1.0F, 1.0F, 0.05F}};

constexpr ParamDesc kRandomWalkParams[] = {
  {"beats", 0.25F, 8.0F, 1.0F, 0.25F},
  {"octave", 1.0F, 6.0F, 4.0F, 1.0F},
  {"range", 1.0F, 21.0F, 7.0F, 1.0F},
  {"leap", 1.0F, 7.0F, 2.0F, 1.0F},
  {"chance", 0.0F, 1.0F, 0.8F, 0.05F},
  {"gate", 0.1F, 4.0F, 0.9F, 0.1F},
  {"velocity", 0.0F, 1.0F, 0.7F, 0.05F},
  {"repeat", 0.0F, 64.0F, 0.0F, 1.0F},
  {"seed", 0.0F, 999.0F, 0.0F, 1.0F, true}};

constexpr ParamDesc kEuclideanParams[] = {
  {"rate", 1.0F, 4.0F, 2.0F, 1.0F},
  {"steps", 1.0F, 32.0F, 8.0F, 1.0F},
  {"hits", 0.0F, 32.0F, 3.0F, 1.0F},
  {"turn", 0.0F, 31.0F, 0.0F, 1.0F},
  {"octave", 1.0F, 6.0F, 3.0F, 1.0F},
  {"degree", 0.0F, 13.0F, 0.0F, 1.0F},
  {"gate", 0.1F, 4.0F, 0.6F, 0.1F},
  {"velocity", 0.0F, 1.0F, 0.8F, 0.05F}};

constexpr ParamDesc kDroneParams[] = {
  {"beats", 1.0F, 64.0F, 16.0F, 1.0F},
  {"octave", 1.0F, 6.0F, 2.0F, 1.0F},
  {"voices", 1.0F, 4.0F, 2.0F, 1.0F},
  {"spread", 1.0F, 7.0F, 4.0F, 1.0F},
  {"drift", 0.0F, 7.0F, 0.0F, 1.0F},
  {"velocity", 0.0F, 1.0F, 0.6F, 0.05F},
  {"seed", 0.0F, 999.0F, 0.0F, 1.0F, true}};

constexpr ParamDesc kArpeggiatorParams[] = {
  {"rate", 1.0F, 4.0F, 2.0F, 1.0F},
  {"order", 0.0F, 3.0F, 0.0F, 1.0F, true},
  {"octaves", 1.0F, 4.0F, 1.0F, 1.0F},
  {"gate", 0.1F, 4.0F, 0.6F, 0.1F},
  {"velocity", 0.0F, 1.0F, 1.0F, 0.05F},
  {"seed", 0.0F, 999.0F, 0.0F, 1.0F, true}};

constexpr ParamDesc kDrumsParams[] = {
  {"rate", 1.0F, 4.0F, 2.0F, 1.0F},
  {"tone", 0.25F, 4.0F, 1.0F, 0.05F},
  {"decay", 0.2F, 4.0F, 1.0F, 0.1F},
  {"gain", 0.0F, 1.0F, 0.8F, 0.05F},
  {"length", 1.0F, 32.0F, 16.0F, 1.0F}};

constexpr ParamDesc kOscillatorParams[] = {
  {"shape", 0.0F, 4.0F, 2.0F, 1.0F, true},
  {"attack", 0.002F, 4.0F, 0.01F, 0.01F},
  {"decay", 0.01F, 4.0F, 0.25F, 0.05F},
  {"sustain", 0.0F, 1.0F, 0.5F, 0.05F},
  {"release", 0.01F, 4.0F, 0.2F, 0.05F},
  {"cutoff", 0.0F, 1.0F, 0.6F, 0.05F},
  {"detune", 0.0F, 1.0F, 0.2F, 0.05F},
  {"sweep", -48.0F, 48.0F, 0.0F, 1.0F},
  {"sweep_time", 0.005F, 2.0F, 0.1F, 0.005F},
  {"pan", -1.0F, 1.0F, 0.0F, 0.05F},
  {"gain", 0.0F, 1.0F, 0.6F, 0.05F}};

constexpr ParamDesc kSoundfontParams[] = {
  {"bank", 0.0F, 128.0F, 0.0F, 1.0F, true},
  {"program", 0.0F, 127.0F, 0.0F, 1.0F, true},
  {"pan", -1.0F, 1.0F, 0.0F, 0.05F},
  {"gain", 0.0F, 1.0F, 0.6F, 0.05F}};

constexpr ParamDesc kDelayParams[] = {
  {"beats", 0.25F, 2.0F, 0.75F, 0.25F, true},
  {"feedback", 0.0F, 0.9F, 0.45F, 0.05F},
  {"mix", 0.0F, 1.0F, 0.4F, 0.05F}};

constexpr ParamDesc kReverbParams[] = {
  {"size", 0.0F, 1.0F, 0.7F, 0.05F},
  {"damping", 0.0F, 1.0F, 0.4F, 0.05F},
  {"mix", 0.0F, 1.0F, 0.35F, 0.05F}};

constexpr ParamDesc kVibratoParams[] = {
  {"rate", 0.5F, 12.0F, 5.5F, 0.1F},
  {"depth", 0.0F, 2.0F, 0.3F, 0.05F},
  {"mix", 0.0F, 1.0F, 1.0F, 0.05F}};

constexpr ParamDesc kPitchParams[] = {
  {"shift", -24.0F, 24.0F, 0.0F, 0.5F},
  {"depth", 0.0F, 12.0F, 1.0F, 0.1F},
  {"beats", 0.25F, 16.0F, 4.0F, 0.25F, true},
  {"shape", 0.0F, 5.0F, 0.0F, 1.0F, true},
  {"mix", 0.0F, 1.0F, 1.0F, 0.05F}};

constexpr ParamDesc kSpeakerParams[] = {{"pan", -1.0F, 1.0F, 0.0F, 0.05F}, {"gain", 0.0F, 1.0F, 0.8F, 0.05F}};

constexpr std::array<ElementDesc, static_cast<std::size_t>(ElementType::_kN)> kDescs{{
  {"sequencer", "Sequencer", SignalKind::kNone, SignalKind::kNotes, kSequencerParams, 8, 32, false},
  {"piano_roll", "Piano roll", SignalKind::kNone, SignalKind::kNotes, kPianoRollParams, 0, 0, true},
  {"random_walk", "Random walk", SignalKind::kNone, SignalKind::kNotes, kRandomWalkParams, 0, 0, false},
  {"euclidean", "Euclidean rhythm", SignalKind::kNone, SignalKind::kNotes, kEuclideanParams, 0, 0, false},
  {"drone", "Drone", SignalKind::kNone, SignalKind::kNotes, kDroneParams, 0, 0, true},
  {"arpeggiator", "Arpeggiator", SignalKind::kNotes, SignalKind::kNotes, kArpeggiatorParams, 0, 0, false},
  {"drums", "Drums", SignalKind::kNone, SignalKind::kAudio, kDrumsParams, 4, 32, true},
  {"oscillator", "Oscillator", SignalKind::kNotes, SignalKind::kAudio, kOscillatorParams, 0, 0, false},
  {"soundfont", "Soundfont", SignalKind::kNotes, SignalKind::kAudio, kSoundfontParams, 0, 0, false},
  {"delay", "Delay", SignalKind::kAudio, SignalKind::kAudio, kDelayParams, 0, 0, false},
  {"reverb", "Reverb", SignalKind::kAudio, SignalKind::kAudio, kReverbParams, 0, 0, false},
  {"vibrato", "Vibrato", SignalKind::kAudio, SignalKind::kAudio, kVibratoParams, 0, 0, false},
  {"pitch", "Pitch modulation", SignalKind::kAudio, SignalKind::kAudio, kPitchParams, 0, 0, false},
  {"speaker", "Speaker", SignalKind::kAudio, SignalKind::kNone, kSpeakerParams, 0, 0, false},
}};
}  // namespace

const ElementDesc& describe(ElementType type)
{
  LVL_SOUND_ASSERT(type < ElementType::_kN, "not an element type");
  return kDescs[static_cast<std::size_t>(type)];
}

ElementType find_element_type(std::string_view name)
{
  const auto it = std::ranges::find(kDescs, name, [](const ElementDesc& d) { return std::string_view{d.name}; });
  return static_cast<ElementType>(it - kDescs.begin());
}

int find_param(ElementType type, std::string_view name)
{
  const auto params = describe(type).params;
  const auto it = std::ranges::find(params, name, [](const ParamDesc& p) { return std::string_view{p.name}; });
  return it == params.end() ? -1 : static_cast<int>(it - params.begin());
}

Params default_params(ElementType type)
{
  Params params = {};
  std::ranges::transform(describe(type).params, params.begin(), &ParamDesc::init);
  return params;
}

float clamp_param(ElementType type, std::size_t param, float value)
{
  const ParamDesc& desc = describe(type).params[param];
  const float v = std::clamp(value, desc.min, desc.max);
  return desc.step == 1.0F ? std::round(v) : v;
}

void set_step(Pattern& pattern, ElementType type, int step, int row, bool on)
{
  const ElementDesc& desc = describe(type);
  if (step < 0 or row < 0 or step >= desc.steps or row >= desc.rows)
  {
    return;
  }
  auto& mask = pattern.steps[static_cast<std::size_t>(step)];
  const auto bit = static_cast<std::uint8_t>(1U << row);
  mask = static_cast<std::uint8_t>(on ? ((desc.polyphonic ? mask : 0U) | bit) : (mask & ~bit));
}

}  // namespace lvl::sound
