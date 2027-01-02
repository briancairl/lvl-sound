/**
 * @copyright 2026-present Brian Cairl
 *
 * @file song.cpp
 */

// C++ Standard Library
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iterator>
#include <limits>
#include <memory>
#include <tuple>
#include <type_traits>

// LVL
#include "lvl/sound/assert.hpp"
#include "lvl/sound/song.hpp"

namespace lvl::sound
{
namespace
{
/// In place, since one on its way there would take up over half of WebAssembly's stack
void make_empty(Song& song)
{
  static_assert(std::is_trivially_destructible_v<Song>);
  std::construct_at(&song);
}

/// Whether <code>to</code> can be reached from <code>from</code>. The wires close no loop, so this ends.
[[nodiscard]] bool reaches(const Song& song, std::size_t from, std::size_t to)
{
  if (from == to)
  {
    return true;
  }
  return std::ranges::any_of(
    song.all_wires(), [&](const Wire& w) { return w.from == from and reaches(song, w.to, to); });
}

/// Makes room in the note table where a clip is for a different number of notes, moving the clips after it
void resize_clip(Song& song, std::size_t scene, std::size_t element, std::size_t count)
{
  Clip& clip = song.parts[scene][element].clip;
  const std::size_t tail = clip.first + clip.count;
  const std::size_t moved_to = clip.first + count;
  auto* const notes = song.notes.data();
  if (moved_to < tail)
  {
    std::copy(notes + tail, notes + song.note_count, notes + moved_to);
  }
  else
  {
    std::copy_backward(notes + tail, notes + song.note_count, notes + song.note_count + (moved_to - tail));
  }
  song.note_count = song.note_count - clip.count + count;
  clip.count = static_cast<std::uint32_t>(count);

  std::uint32_t first = 0;
  for (auto& parts : song.parts)
  {
    for (Part& part : parts)
    {
      part.clip.first = first;
      first += part.clip.count;
    }
  }
}

Status
check_notes(const Song& song, std::size_t scene, std::size_t element, std::span<const Note> notes, std::int32_t length)
{
  LVL_SOUND_ASSERT(scene < song.scene_count and element < song.element_count, "no such scene or element");
  const Element& e = song.elements[element];
  if (e.type != ElementType::kPianoRoll)
  {
    return Status::error("'%s' is not a piano roll", e.name.c_str());
  }
  if (length < 1 or length > kMaxTicks)
  {
    return Status::error("a clip cannot be %d ticks long", length);
  }
  for (const Note& n : notes)
  {
    if (
      n.start < 0 or n.start > kMaxTicks or n.length < 1 or n.length > kMaxTicks or n.pitch > 127 or n.velocity < 1 or
      n.velocity > 127)
    {
      return Status::error(
        "a note of '%s' cannot be played: start %d, length %d, pitch %d, velocity %d",
        e.name.c_str(),
        n.start,
        n.length,
        n.pitch,
        n.velocity);
    }
  }
  return {};
}

/// Whether there is a parameter that something may drive
Status check_driven(const Song& song, std::size_t element, std::size_t param)
{
  if (element >= song.element_count)
  {
    return Status::error("no such element");
  }
  const Element& e = song.elements[element];
  const auto params = describe(e.type).params;
  if (param >= params.size())
  {
    return Status::error("'%s' has no such parameter", e.name.c_str());
  }
  if (params[param].fixed)
  {
    return Status::error("nothing can drive the '%s' of '%s'", params[param].name, e.name.c_str());
  }
  return {};
}

/// Whether so much may be added to a parameter. Written so that what is not a number may not.
Status check_added(const Song& song, std::size_t element, std::size_t param, float value)
{
  const Element& e = song.elements[element];
  const ParamDesc& desc = describe(e.type).params[param];
  const float most = desc.max - desc.min;
  if (!(value >= -most and value <= most))
  {
    return Status::error(
      "the '%s' of '%s' can change by at most %g", desc.name, e.name.c_str(), static_cast<double>(most));
  }
  return {};
}

Status check_curve(
  const Song& song,
  std::size_t scene,
  std::size_t element,
  std::size_t param,
  std::span<const CurvePoint> points,
  std::int32_t length,
  std::optional<GameSignal> signal)
{
  LVL_SOUND_ASSERT(scene < song.scene_count, "no such scene");
  LVL_SOUND_ASSERT(!signal or *signal < GameSignal::_kN, "no such signal");
  if (Status s = check_driven(song, element, param); !s.ok())
  {
    return s;
  }
  if (signal and find_curve(song, scene, element, param) == nullptr)
  {
    return Status::error("there is no curve for a signal to turn into another");
  }
  if (length < 1 or length > kMaxTicks)
  {
    return Status::error("a curve cannot be %d ticks long", length);
  }
  if (points.empty())
  {
    return Status::error("a curve needs a point");
  }
  for (const CurvePoint& p : points)
  {
    if (p.tick < 0 or p.tick > kMaxTicks)
    {
      return Status::error("a curve cannot have a point at %d ticks", p.tick);
    }
    if (Status s = check_added(song, element, param, p.value); !s.ok())
    {
      return s;
    }
  }
  return {};
}

[[nodiscard]] ParamCurve make_curve(
  std::size_t scene,
  std::size_t element,
  std::size_t param,
  std::size_t count,
  std::int32_t length,
  std::optional<GameSignal> signal)
{
  return {
    .scene = static_cast<std::uint8_t>(scene),
    .element = static_cast<std::uint8_t>(element),
    .param = static_cast<std::uint8_t>(param),
    .count = static_cast<std::uint32_t>(count),
    .length = length,
    .second = signal.has_value(),
    .signal = signal.value_or(GameSignal::kDaylight)};
}

[[nodiscard]] auto order_of(const ParamCurve& c) { return std::tuple{c.scene, c.element, c.param, c.second}; }

void pack_curves(Song& song)
{
  std::uint32_t first = 0;
  for (ParamCurve& c : std::span{song.curves}.first(song.curve_count))
  {
    c.first = first;
    first += c.count;
  }
  song.curve_point_count = first;
}

/// Puts a curve where it belongs, and the points that are written past the end of the song's own
void insert_curve(Song& song, ParamCurve curve)
{
  const auto curves = std::span{song.curves}.first(song.curve_count);
  const auto at = std::ranges::upper_bound(curves, order_of(curve), {}, order_of) - curves.begin();
  const auto end = static_cast<std::ptrdiff_t>(song.curve_point_count);
  const auto first =
    at == std::ssize(curves) ? end : static_cast<std::ptrdiff_t>(curves[static_cast<std::size_t>(at)].first);
  const auto points = song.curve_points.begin();
  // In order, and two at one tick in the order that they came in. This asks for no memory, as a stable sort does.
  for (auto i = points + end; i != points + end + curve.count; ++i)
  {
    std::rotate(std::ranges::upper_bound(points + end, i, i->tick, {}, &CurvePoint::tick), i, i + 1);
  }
  std::rotate(points + first, points + end, points + end + curve.count);
  std::copy_backward(
    song.curves.begin() + at, song.curves.begin() + std::ssize(curves), song.curves.begin() + std::ssize(curves) + 1);
  song.curves[static_cast<std::size_t>(at)] = curve;
  ++song.curve_count;
  pack_curves(song);
}

/// Takes the curves of which something is true, and their points
template <typename Fn> void remove_curves(Song& song, Fn gone)
{
  std::size_t kept = 0;
  std::size_t points = 0;
  for (const ParamCurve c : song.all_curves())
  {
    if (!gone(c))
    {
      std::copy_n(song.curve_points.begin() + c.first, c.count, song.curve_points.begin() + std::ptrdiff_t(points));
      points += c.count;
      song.curves[kept++] = c;
    }
  }
  song.curve_count = kept;
  pack_curves(song);
}

void sort_notes(std::span<Note> notes)
{
  std::ranges::sort(notes, {}, [](const Note& n) { return std::tie(n.start, n.pitch, n.length, n.velocity); });
}
}  // namespace

Status create(Song& song, Arena& arena, std::size_t note_capacity)
{
  std::span<Note> notes;
  if (!allocate(arena, note_capacity, notes))
  {
    return Status::error("no memory for a song of %zu notes", note_capacity);
  }
  make_empty(song);
  song.notes = notes;
  return {};
}

void clear(Song& song)
{
  const auto notes = song.notes;
  make_empty(song);
  song.notes = notes;
}

Status copy(const Song& from, Song& to)
{
  if (from.note_count > to.notes.size())
  {
    return Status::error("no room for the song's %zu notes", from.note_count);
  }
  const auto notes = to.notes;
  to = from;
  to.notes = notes;
  std::copy_n(from.notes.data(), from.note_count, notes.data());
  return {};
}

std::size_t find_element(const Song& song, std::string_view name)
{
  for (std::size_t i = 0; i < song.element_count; ++i)
  {
    if (song.elements[i].name == name)
    {
      return i;
    }
  }
  return kNoElement;
}

std::size_t add_element(Song& song, ElementType type)
{
  if (song.element_count == kMaxElements)
  {
    return kNoElement;
  }
  const char* const base = describe(type).name;
  Name name{base};
  for (int n = 2; find_element(song, name.view()) != kNoElement; ++n)
  {
    char text[Name::kCapacity + 1];
    std::snprintf(text, sizeof(text), "%s %d", base, n);
    name = text;
  }
  Params params = default_params(type);
  if (const int seed = find_param(type, "seed"); seed >= 0)
  {
    const auto s = static_cast<std::size_t>(seed);
    while (std::ranges::any_of(
      song.all_elements(), [&](const Element& e) { return e.type == type and e.params[s] == params[s]; }))
    {
      params[s] += 1.0F;
    }
  }
  song.elements[song.element_count] = Element{.name = name, .type = type, .params = params};
  return song.element_count++;
}

void remove_element(Song& song, std::size_t element)
{
  LVL_SOUND_ASSERT(element < song.element_count, "no such element");
  for (std::size_t s = 0; s < song.scene_count; ++s)
  {
    resize_clip(song, s, element, 0);
    auto& parts = song.parts[s];
    std::copy(
      parts.begin() + static_cast<std::ptrdiff_t>(element) + 1,
      parts.end(),
      parts.begin() + static_cast<std::ptrdiff_t>(element));
    // The last keeps its place in the packed table, with nothing in it
    parts.back() = Part{.clip = {.first = parts[kMaxElements - 2].clip.first + parts[kMaxElements - 2].clip.count}};
  }
  const auto wires = std::span{song.wires}.first(song.wire_count);
  const auto gone =
    std::ranges::remove_if(wires, [element](const Wire& w) { return w.from == element or w.to == element; });
  song.wire_count -= gone.size();
  for (Wire& w : std::span{song.wires}.first(song.wire_count))
  {
    w.from = static_cast<std::uint8_t>(w.from - (w.from > element ? 1 : 0));
    w.to = static_cast<std::uint8_t>(w.to - (w.to > element ? 1 : 0));
  }
  const auto modulations = std::span{song.modulations}.first(song.modulation_count);
  song.modulation_count -=
    std::ranges::remove_if(modulations, [element](const Modulation& m) { return m.element == element; }).size();
  for (Modulation& m : std::span{song.modulations}.first(song.modulation_count))
  {
    m.element = static_cast<std::uint8_t>(m.element - (m.element > element ? 1 : 0));
  }
  const auto waves = std::span{song.waves}.first(song.wave_count);
  song.wave_count -=
    std::ranges::remove_if(waves, [element](const ParamWave& w) { return w.element == element; }).size();
  for (ParamWave& w : std::span{song.waves}.first(song.wave_count))
  {
    w.element = static_cast<std::uint8_t>(w.element - (w.element > element ? 1 : 0));
  }
  remove_curves(song, [element](const ParamCurve& c) { return c.element == element; });
  for (ParamCurve& c : std::span{song.curves}.first(song.curve_count))
  {
    c.element = static_cast<std::uint8_t>(c.element - (c.element > element ? 1 : 0));
  }
  const auto elements = std::span{song.elements}.first(song.element_count);
  std::copy(
    elements.begin() + static_cast<std::ptrdiff_t>(element) + 1,
    elements.end(),
    elements.begin() + static_cast<std::ptrdiff_t>(element));
  song.elements[--song.element_count] = Element{};
}

Status connect(Song& song, std::size_t from, std::size_t to)
{
  if (from >= song.element_count or to >= song.element_count)
  {
    return Status::error("no such element");
  }
  const ElementDesc& source = describe(song.elements[from].type);
  const ElementDesc& sink = describe(song.elements[to].type);
  if (source.output == SignalKind::kNone)
  {
    return Status::error("'%s' has nothing to wire from", song.elements[from].name.c_str());
  }
  if (source.output != sink.input)
  {
    return Status::error(
      "'%s' does not take %s, which is what '%s' gives",
      song.elements[to].name.c_str(),
      source.output == SignalKind::kNotes ? "notes" : "sound",
      song.elements[from].name.c_str());
  }
  const Wire wire{static_cast<std::uint8_t>(from), static_cast<std::uint8_t>(to)};
  if (std::ranges::count(song.all_wires(), wire) > 0)
  {
    return Status::error(
      "'%s' is already wired to '%s'", song.elements[from].name.c_str(), song.elements[to].name.c_str());
  }
  if (reaches(song, to, from))
  {
    return Status::error("that wire would close a loop");
  }
  if (song.wire_count == kMaxWires)
  {
    return Status::error("a song has at most %zu wires", kMaxWires);
  }
  song.wires[song.wire_count++] = wire;
  return {};
}

bool disconnect(Song& song, std::size_t from, std::size_t to)
{
  const auto wires = std::span{song.wires}.first(song.wire_count);
  const auto it = std::ranges::find_if(wires, [&](const Wire& w) { return w.from == from and w.to == to; });
  if (it == wires.end())
  {
    return false;
  }
  std::copy(it + 1, wires.end(), it);
  --song.wire_count;
  return true;
}

std::size_t find_scene(const Song& song, std::string_view name)
{
  const auto scenes = std::span{song.scenes}.first(song.scene_count);
  return static_cast<std::size_t>(
    std::ranges::find_if(scenes, [&](const Name& n) { return n == name; }) - scenes.begin());
}

Status add_scene(Song& song, std::string_view name, const std::size_t* like)
{
  if (name.empty() or name.size() > Name::kCapacity)
  {
    return Status::error("a scene needs a name of 1 to %zu letters", Name::kCapacity);
  }
  if (find_scene(song, name) != song.scene_count)
  {
    return Status::error("there is a scene '%.*s' already", static_cast<int>(name.size()), name.data());
  }
  if (song.scene_count == kMaxScenes)
  {
    return Status::error("a song has at most %zu scenes", kMaxScenes);
  }
  const std::size_t scene = song.scene_count;
  if (like != nullptr)
  {
    LVL_SOUND_ASSERT(*like < song.scene_count, "no such scene");
    const auto& source = song.parts[*like];
    const std::size_t first = source.front().clip.first;
    const std::size_t count = source.back().clip.first + source.back().clip.count - first;
    if (count > song.notes.size() - song.note_count)
    {
      return Status::error("no room for the scene's %zu notes", count);
    }
    std::size_t curves = 0;
    std::size_t points = 0;
    for (const ParamCurve& c : song.all_curves())
    {
      curves += c.scene == *like ? 1 : 0;
      points += c.scene == *like ? c.count : 0;
    }
    if (curves > kMaxCurves - song.curve_count or points > kMaxCurvePoints - song.curve_point_count)
    {
      return Status::error("no room for the scene's %zu curves of %zu points", curves, points);
    }
    // The new scene is the last, and so are its curves. They are in order, so a first one is there before its second.
    for (std::size_t i = 0, n = song.curve_count; i < n; ++i)
    {
      if (ParamCurve c = song.curves[i]; c.scene == *like)
      {
        std::ranges::copy(points_of(song, c), song.curve_points.begin() + std::ptrdiff_t(song.curve_point_count));
        c.scene = static_cast<std::uint8_t>(scene);
        insert_curve(song, c);
      }
    }
    std::copy_n(song.notes.data() + first, count, song.notes.data() + song.note_count);
    song.parts[scene] = source;
    for (Part& part : song.parts[scene])
    {
      part.clip.first = static_cast<std::uint32_t>(part.clip.first - first + song.note_count);
    }
    song.note_count += count;
    for (std::size_t s = scene + 1; s < kMaxScenes; ++s)
    {
      for (Part& part : song.parts[s])
      {
        part.clip.first = static_cast<std::uint32_t>(song.note_count);
      }
    }
  }
  song.scenes[scene] = name;
  ++song.scene_count;
  return {};
}

void remove_scene(Song& song, std::size_t scene)
{
  LVL_SOUND_ASSERT(scene < song.scene_count, "no such scene");
  if (song.scene_count == 1)
  {
    return;
  }
  for (std::size_t e = 0; e < song.element_count; ++e)
  {
    resize_clip(song, scene, e, 0);
  }
  const auto at = static_cast<std::ptrdiff_t>(scene);
  std::copy(song.parts.begin() + at + 1, song.parts.end(), song.parts.begin() + at);
  std::copy(song.scenes.begin() + at + 1, song.scenes.end(), song.scenes.begin() + at);
  song.parts.back().fill(Part{.clip = {.first = static_cast<std::uint32_t>(song.note_count)}});
  song.scenes[--song.scene_count] = Name{};
  const auto rules = std::span{song.scene_rules}.first(song.scene_rule_count);
  song.scene_rule_count -=
    std::ranges::remove_if(rules, [scene](const SceneRule& r) { return r.scene == scene; }).size();
  for (SceneRule& r : std::span{song.scene_rules}.first(song.scene_rule_count))
  {
    r.scene = static_cast<std::uint8_t>(r.scene - (r.scene > scene ? 1 : 0));
  }
  remove_curves(song, [scene](const ParamCurve& c) { return c.scene == scene; });
  for (ParamCurve& c : std::span{song.curves}.first(song.curve_count))
  {
    c.scene = static_cast<std::uint8_t>(c.scene - (c.scene > scene ? 1 : 0));
  }
}

const Modulation* find_modulation(const Song& song, std::size_t element, std::size_t param)
{
  const auto all = song.all_modulations();
  const auto it =
    std::ranges::find_if(all, [&](const Modulation& m) { return m.element == element and m.param == param; });
  return it == all.end() ? nullptr : &*it;
}

Status set_modulation(Song& song, const Modulation& modulation)
{
  if (modulation.element >= song.element_count or modulation.signal >= GameSignal::_kN)
  {
    return Status::error("no such element or signal");
  }
  if (Status s = check_driven(song, modulation.element, modulation.param); !s.ok())
  {
    return s;
  }
  const Element& e = song.elements[modulation.element];
  const ParamDesc& desc = describe(e.type).params[modulation.param];
  // Written so that what is not a number is not in range either
  const auto in_range = [&desc](float v) { return v >= desc.min and v <= desc.max; };
  if (!in_range(modulation.from) or !in_range(modulation.to))
  {
    return Status::error(
      "the '%s' of '%s' goes from %g to %g",
      desc.name,
      e.name.c_str(),
      static_cast<double>(desc.min),
      static_cast<double>(desc.max));
  }
  if (const Modulation* const old = find_modulation(song, modulation.element, modulation.param); old != nullptr)
  {
    song.modulations[static_cast<std::size_t>(old - song.modulations.data())] = modulation;
    return {};
  }
  if (song.modulation_count == kMaxModulations)
  {
    return Status::error("signals can drive at most %zu parameters of a song", kMaxModulations);
  }
  song.modulations[song.modulation_count++] = modulation;
  return {};
}

bool remove_modulation(Song& song, std::size_t element, std::size_t param)
{
  const Modulation* const m = find_modulation(song, element, param);
  if (m == nullptr)
  {
    return false;
  }
  const auto all = std::span{song.modulations}.first(song.modulation_count);
  const auto at = all.begin() + (m - song.modulations.data());
  std::copy(at + 1, all.end(), at);
  --song.modulation_count;
  return true;
}

const ParamWave* find_wave(const Song& song, std::size_t element, std::size_t param)
{
  const auto all = song.all_waves();
  const auto it =
    std::ranges::find_if(all, [&](const ParamWave& w) { return w.element == element and w.param == param; });
  return it == all.end() ? nullptr : &*it;
}

Status set_wave(Song& song, const ParamWave& wave)
{
  if (Status s = check_driven(song, wave.element, wave.param); !s.ok())
  {
    return s;
  }
  if (Status s = check_added(song, wave.element, wave.param, wave.amount); !s.ok())
  {
    return s;
  }
  if (static_cast<std::size_t>(wave.shape) >= pitch::kShapeNames.size())
  {
    return Status::error("no such shape");
  }
  if (!(wave.beats >= kMinWaveBeats and wave.beats <= kMaxWaveBeats))
  {
    return Status::error(
      "a wave is from %g to %g beats long", static_cast<double>(kMinWaveBeats), static_cast<double>(kMaxWaveBeats));
  }
  if (const ParamWave* const old = find_wave(song, wave.element, wave.param); old != nullptr)
  {
    song.waves[static_cast<std::size_t>(old - song.waves.data())] = wave;
    return {};
  }
  if (song.wave_count == kMaxWaves)
  {
    return Status::error("at most %zu parameters of a song can have waves", kMaxWaves);
  }
  song.waves[song.wave_count++] = wave;
  return {};
}

bool remove_wave(Song& song, std::size_t element, std::size_t param)
{
  const ParamWave* const w = find_wave(song, element, param);
  if (w == nullptr)
  {
    return false;
  }
  const auto all = std::span{song.waves}.first(song.wave_count);
  const auto at = all.begin() + (w - song.waves.data());
  std::copy(at + 1, all.end(), at);
  --song.wave_count;
  return true;
}

const ParamCurve* find_curve(const Song& song, std::size_t scene, std::size_t element, std::size_t param, bool second)
{
  const auto all = song.all_curves();
  const auto it = std::ranges::find_if(all, [&](const ParamCurve& c) {
    return c.scene == scene and c.element == element and c.param == param and c.second == second;
  });
  return it == all.end() ? nullptr : &*it;
}

std::span<const CurvePoint> points_of(const Song& song, const ParamCurve& curve)
{
  return std::span{song.curve_points}.subspan(curve.first, curve.count);
}

float curve_at(const Song& song, const ParamCurve& curve, double tick)
{
  const auto points = points_of(song, curve);
  const auto length = static_cast<double>(curve.length);
  // A one-shot that rings out stays where it got to, rather than beginning again
  const double end = song.one_shot ? static_cast<double>(song.length) : std::numeric_limits<double>::infinity();
  double at = std::fmod(std::min(tick, end), length);
  at = tick >= end and at == 0.0 ? length : at;
  const auto next =
    std::ranges::upper_bound(points, at, {}, [](const CurvePoint& p) { return static_cast<double>(p.tick); });
  if (next == points.begin())
  {
    return points.front().value;
  }
  const CurvePoint& a = *(next - 1);
  if (next == points.end())
  {
    return a.value;
  }
  return a.value + (next->value - a.value) * static_cast<float>((at - a.tick) / (next->tick - a.tick));
}

float curve_at(const Song& song, const ParamCurve& curve, double tick, const GameSignals& signals)
{
  const float from = curve_at(song, curve, tick);
  const ParamCurve* const second = find_curve(song, curve.scene, curve.element, curve.param, true);
  if (second == nullptr or curve.second)
  {
    return from;
  }
  const float part = signals[static_cast<std::size_t>(second->signal)];
  return from + (curve_at(song, *second, tick) - from) * part;
}

Status set_curve(
  Song& song,
  std::size_t scene,
  std::size_t element,
  std::size_t param,
  std::span<const CurvePoint> points,
  std::int32_t length,
  std::optional<GameSignal> signal)
{
  if (Status s = check_curve(song, scene, element, param, points, length, signal); !s.ok())
  {
    return s;
  }
  const ParamCurve* const old = find_curve(song, scene, element, param, signal.has_value());
  if (old == nullptr and song.curve_count == kMaxCurves)
  {
    return Status::error("a song has at most %zu curves", kMaxCurves);
  }
  if (points.size() > kMaxCurvePoints - song.curve_point_count + (old == nullptr ? 0 : old->count))
  {
    return Status::error("the curves of a song have at most %zu points", kMaxCurvePoints);
  }
  if (old != nullptr)
  {
    // And not the second with the first
    remove_curves(song, [key = order_of(*old)](const ParamCurve& c) { return order_of(c) == key; });
  }
  std::ranges::copy(points, song.curve_points.begin() + std::ptrdiff_t(song.curve_point_count));
  insert_curve(song, make_curve(scene, element, param, points.size(), length, signal));
  return {};
}

Status commit_curve(
  Song& song,
  std::size_t scene,
  std::size_t element,
  std::size_t param,
  std::size_t count,
  std::int32_t length,
  std::optional<GameSignal> signal)
{
  LVL_SOUND_ASSERT(count <= kMaxCurvePoints - song.curve_point_count, "there was no room for the points");
  const auto points = std::span{song.curve_points}.subspan(song.curve_point_count, count);
  if (Status s = check_curve(song, scene, element, param, points, length, signal); !s.ok())
  {
    return s;
  }
  LVL_SOUND_ASSERT(find_curve(song, scene, element, param, signal.has_value()) == nullptr, "there is a curve already");
  if (song.curve_count == kMaxCurves)
  {
    return Status::error("a song has at most %zu curves", kMaxCurves);
  }
  insert_curve(song, make_curve(scene, element, param, count, length, signal));
  return {};
}

bool set_curve_signal(Song& song, std::size_t scene, std::size_t element, std::size_t param, GameSignal signal)
{
  LVL_SOUND_ASSERT(signal < GameSignal::_kN, "no such signal");
  const ParamCurve* const c = find_curve(song, scene, element, param, true);
  if (c == nullptr)
  {
    return false;
  }
  song.curves[static_cast<std::size_t>(c - song.curves.data())].signal = signal;
  return true;
}

bool remove_curve(Song& song, std::size_t scene, std::size_t element, std::size_t param, bool second)
{
  if (find_curve(song, scene, element, param, second) == nullptr)
  {
    return false;
  }
  remove_curves(song, [&](const ParamCurve& c) {
    return c.scene == scene and c.element == element and c.param == param and (c.second or !second);
  });
  return true;
}

Status add_scene_rule(Song& song, const SceneRule& rule)
{
  if (rule.scene >= song.scene_count or rule.signal >= GameSignal::_kN)
  {
    return Status::error("no such scene or signal");
  }
  if (!(rule.from >= 0.0F and rule.from <= 1.0F and rule.to >= 0.0F and rule.to <= 1.0F))
  {
    return Status::error("a signal goes from 0 to 1");
  }
  if (song.scene_rule_count == kMaxSceneRules)
  {
    return Status::error("a song has at most %zu rules for its scenes", kMaxSceneRules);
  }
  song.scene_rules[song.scene_rule_count++] = rule;
  return {};
}

void remove_scene_rule(Song& song, std::size_t rule)
{
  LVL_SOUND_ASSERT(rule < song.scene_rule_count, "no such rule");
  const auto all = std::span{song.scene_rules}.first(song.scene_rule_count);
  const auto at = all.begin() + static_cast<std::ptrdiff_t>(rule);
  std::copy(at + 1, all.end(), at);
  --song.scene_rule_count;
}

bool holds(const SceneRule& rule, float value, float margin)
{
  const bool above = value >= rule.from - margin;
  const bool below = value <= rule.to + margin;
  return rule.from <= rule.to ? above and below : above or below;
}

std::span<const Note> notes_of(const Song& song, std::size_t scene, std::size_t element)
{
  const Clip& clip = song.parts[scene][element].clip;
  return song.notes.subspan(clip.first, clip.count);
}

Status set_notes(Song& song, std::size_t scene, std::size_t element, std::span<const Note> notes, std::int32_t length)
{
  if (Status s = check_notes(song, scene, element, notes, length); !s.ok())
  {
    return s;
  }
  Clip& clip = song.parts[scene][element].clip;
  if (song.note_count - clip.count + notes.size() > song.notes.size())
  {
    return Status::error("the song has room for %zu notes", song.notes.size());
  }
  resize_clip(song, scene, element, notes.size());
  clip.length = length;
  const auto out = song.notes.subspan(clip.first, clip.count);
  std::ranges::copy(notes, out.begin());
  sort_notes(out);
  return {};
}

Status commit_notes(Song& song, std::size_t scene, std::size_t element, std::size_t count, std::int32_t length)
{
  LVL_SOUND_ASSERT(count <= song.notes.size() - song.note_count, "there was no room for the notes");
  const auto notes = song.notes.subspan(song.note_count, count);
  if (Status s = check_notes(song, scene, element, notes, length); !s.ok())
  {
    return s;
  }
  Clip& clip = song.parts[scene][element].clip;
  LVL_SOUND_ASSERT(clip.count == 0 and clip.first == song.note_count, "the notes would not be in their place");
  resize_clip(song, scene, element, count);
  clip.length = length;
  sort_notes(notes);
  return {};
}

}  // namespace lvl::sound
