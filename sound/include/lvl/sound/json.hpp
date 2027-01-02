/**
 * @copyright 2026-present Brian Cairl
 *
 * @file json.hpp
 *
 * Songs as JSON, by whichever <code>nlohmann::basic_json</code> the caller has: this includes none, so that lvl and
 * the game keep theirs in their own arenas. Nothing here throws, or asks the library for something it would throw at.
 */
#pragma once

// C++ Standard Library
#include <charconv>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <string_view>

// LVL
#include "lvl/sound/song.hpp"
#include "lvl/sound/status.hpp"

namespace lvl::sound
{

inline constexpr const char* kSongFormat = "lvl-song";
/// The first had no signals of the game's, and nothing that writes notes by itself. The second had no effects on pitch,
/// the third no waves or curves, and the fourth no curves that signals turn into others.
inline constexpr int kSongVersion = 5;

/// The least that a reader has to know of to play a song as it is: a file says no more, so that one which has nothing
/// new in it is as it always was
[[nodiscard]] inline int version_of(const Song& song)
{
  for (const ParamCurve& c : song.all_curves())
  {
    if (c.second)
    {
      return 5;
    }
  }
  if (song.wave_count > 0 or song.curve_count > 0)
  {
    return 4;
  }
  int version = song.modulation_count > 0 or song.scene_rule_count > 0 ? 2 : 1;
  for (const Element& e : song.all_elements())
  {
    switch (e.type)
    {
    case ElementType::kVibrato:
    case ElementType::kPitch:
      return 3;
    case ElementType::kRandomWalk:
    case ElementType::kEuclidean:
    case ElementType::kDrone:
    case ElementType::kArpeggiator:
      version = 2;
      break;
    default:
      break;
    }
  }
  return version;
}

namespace json_detail
{

template <typename J> [[nodiscard]] typename J::string_t text(std::string_view s) { return {s.data(), s.size()}; }

/// The double which is written with as few digits as the float is
[[nodiscard]] inline double shortest(float value)
{
  char digits[32];
  const auto end = std::to_chars(digits, digits + sizeof(digits), value).ptr;
  double out = value;
  std::from_chars(digits, end, out);
  return out;
}

/// Reads values out of objects, keeping the first thing that was wrong with one
template <typename J> struct Reader
{
  Status status;

  void fail(const char* why) { fail("%s", why); }

  template <typename Arg, typename... Args> void fail(const char* format, Arg arg, Args... args)
  {
    if (status.ok())
    {
      status = Status::error(format, arg, args...);
    }
  }

  [[nodiscard]] static std::string_view view(const J& j)
  {
    const auto& s = j.template get_ref<const typename J::string_t&>();
    return {s.data(), s.size()};
  }

  /// Null if there is none
  [[nodiscard]] const J* find(const J& object, const char* key) const
  {
    const auto it = object.find(key);
    return it == object.end() ? nullptr : &*it;
  }

  const J* need(const J& object, const char* key)
  {
    const J* const j = find(object, key);
    if (j == nullptr)
    {
      fail("'%s' is missing", key);
    }
    return j;
  }

  void number(const J& j, const char* what, double min, double max, bool whole, double& out)
  {
    const double v = j.is_number() ? j.template get<double>() : std::numeric_limits<double>::quiet_NaN();
    if (!(v >= min and v <= max) or (whole and v != std::floor(v)))
    {
      fail("'%s' should be a %snumber from %g to %g", what, whole ? "whole " : "", min, max);
      return;
    }
    out = v;
  }

  /// Left as it is if there is none
  template <typename T> void number(const J& object, const char* key, double min, double max, T& out)
  {
    if (const J* const j = find(object, key); j != nullptr)
    {
      double v = static_cast<double>(out);
      number(*j, key, min, max, std::numeric_limits<T>::is_integer, v);
      out = static_cast<T>(v);
    }
  }

  void boolean(const J& object, const char* key, bool& out)
  {
    if (const J* const j = find(object, key); j != nullptr)
    {
      if (j->is_boolean())
      {
        out = j->template get<bool>();
      }
      else
      {
        fail("'%s' should be true or false", key);
      }
    }
  }

  void name(const J& object, const char* key, Name& out)
  {
    if (const J* const j = need(object, key); j != nullptr)
    {
      if (!j->is_string() or view(*j).size() > Name::kCapacity)
      {
        fail("'%s' should be a text of at most %zu letters", key, Name::kCapacity);
        return;
      }
      out = view(*j);
    }
  }

  /// Which of <code>names</code> a value is
  template <typename Names> std::size_t one_of(const J& object, const char* key, const Names& names)
  {
    const J* const j = need(object, key);
    for (std::size_t i = 0; j != nullptr and j->is_string() and i < names.size(); ++i)
    {
      if (view(*j) == names[i])
      {
        return i;
      }
    }
    fail("'%s' is not one that there is", key);
    return 0;
  }

  [[nodiscard]] bool is_object(const J& j, const char* what)
  {
    if (!j.is_object())
    {
      fail("'%s' should be an object", what);
    }
    return j.is_object();
  }

  /// Null unless there is one, and it is an array
  const J* array(const J& object, const char* key)
  {
    const J* const j = find(object, key);
    if (j != nullptr and !j->is_array())
    {
      fail("'%s' should be a list", key);
      return nullptr;
    }
    return j;
  }
};

template <typename J> void read_element(Reader<J>& r, const J& j, Song& song)
{
  Name name;
  Name type_name;
  if (!r.is_object(j, "elements"))
  {
    return;
  }
  r.name(j, "name", name);
  r.name(j, "type", type_name);
  if (!r.status.ok())
  {
    return;
  }
  const ElementType type = find_element_type(type_name.view());
  if (type == ElementType::_kN)
  {
    r.fail("'%s' is of the type '%s', which there is not", name.c_str(), type_name.c_str());
    return;
  }
  if (name.empty() or find_element(song, name.view()) != kNoElement)
  {
    r.fail("an element needs a name that no other has, not '%s'", name.c_str());
    return;
  }
  const std::size_t index = add_element(song, type);
  if (index == kNoElement)
  {
    r.fail("a song has at most %zu elements", kMaxElements);
    return;
  }
  Element& e = song.elements[index];
  e.name = name;
  if (const J* const params = r.find(j, "params"); params != nullptr and r.is_object(*params, "params"))
  {
    for (auto it = params->begin(); it != params->end(); ++it)
    {
      const auto& key = it.key();
      const int p = find_param(type, {key.data(), key.size()});
      if (p < 0)
      {
        r.fail("'%s' has no parameter '%s'", name.c_str(), key.c_str());
        return;
      }
      const ParamDesc& desc = describe(type).params[static_cast<std::size_t>(p)];
      double v = desc.init;
      r.number(*it, desc.name, desc.min, desc.max, desc.step == 1.0F, v);
      e.params[static_cast<std::size_t>(p)] = clamp_param(type, static_cast<std::size_t>(p), static_cast<float>(v));
    }
  }
  if (const J* const at = r.array(j, "position"); at != nullptr)
  {
    double x = 0.0;
    double y = 0.0;
    if (at->size() != 2)
    {
      r.fail("'position' should be two numbers");
      return;
    }
    r.number((*at)[0], "position", -1e6, 1e6, false, x);
    r.number((*at)[1], "position", -1e6, 1e6, false, y);
    e.x = static_cast<float>(x);
    e.y = static_cast<float>(y);
  }
}

template <typename J> [[nodiscard]] GameSignal read_signal(Reader<J>& r, const J& j)
{
  Name name;
  r.name(j, "signal", name);
  const GameSignal signal = find_game_signal(name.view());
  if (signal == GameSignal::_kN)
  {
    r.fail("there is no signal '%s'", name.c_str());
  }
  return signal;
}

/// One curve of a parameter, the second if it is given a signal
template <typename J>
void read_curve(
  Reader<J>& r,
  const J& j,
  Song& song,
  std::size_t scene,
  std::size_t element,
  std::size_t param,
  std::optional<GameSignal> signal = {})
{
  const Element& e = song.elements[element];
  r.need(j, "points");
  r.need(j, "length");
  const J* const points = r.array(j, "points");
  std::int32_t length = 0;
  r.number(j, "length", 1, kMaxTicks, length);
  if (!r.status.ok())
  {
    return;
  }
  const auto room = std::span{song.curve_points}.subspan(song.curve_point_count);
  if (points->size() > room.size())
  {
    r.fail("the curves of a song have at most %zu points", kMaxCurvePoints);
    return;
  }
  const ParamDesc& desc = describe(e.type).params[param];
  const double most = static_cast<double>(desc.max - desc.min);
  for (std::size_t i = 0; i < points->size(); ++i)
  {
    const J& point = (*points)[i];
    if (!point.is_array() or point.size() != 2)
    {
      r.fail("a point of a curve of '%s' should be its tick and its value", e.name.c_str());
      return;
    }
    double tick = 0.0;
    double value = 0.0;
    r.number(point[0], "tick", 0, kMaxTicks, true, tick);
    r.number(point[1], desc.name, -most, most, false, value);
    room[i] = {static_cast<std::int32_t>(tick), static_cast<float>(value)};
  }
  if (r.status.ok())
  {
    r.status = commit_curve(song, scene, element, param, points->size(), length, signal);
  }
}

/// The curves of an element in a scene, by the parameter that each is for
template <typename J> void read_curves(Reader<J>& r, const J& j, Song& song, std::size_t scene, std::size_t element)
{
  const Element& e = song.elements[element];
  for (auto it = j.begin(); it != j.end() and r.status.ok(); ++it)
  {
    const auto& key = it.key();
    const int p = find_param(e.type, {key.data(), key.size()});
    if (p < 0)
    {
      r.fail("there is a curve for the '%s' of '%s', which there is not", key.c_str(), e.name.c_str());
      return;
    }
    if (!r.is_object(*it, "curves"))
    {
      return;
    }
    const auto param = static_cast<std::size_t>(p);
    read_curve(r, *it, song, scene, element, param);
    const J* const second = r.status.ok() ? r.find(*it, "second") : nullptr;
    if (second == nullptr or !r.is_object(*second, "second"))
    {
      continue;
    }
    if (const GameSignal signal = read_signal(r, *second); r.status.ok())
    {
      read_curve(r, *second, song, scene, element, param, signal);
    }
  }
}

template <typename J> void read_part(Reader<J>& r, const J& j, Song& song, std::size_t scene, std::size_t element)
{
  Part& part = song.parts[scene][element];
  const Element& e = song.elements[element];
  const ElementDesc& desc = describe(e.type);
  if (!r.is_object(j, e.name.c_str()))
  {
    return;
  }
  r.boolean(j, "muted", part.muted);
  if (const J* const rows = r.array(j, "steps"); rows != nullptr)
  {
    if (rows->size() > static_cast<std::size_t>(desc.rows))
    {
      r.fail("'%s' has %d rows of steps", e.name.c_str(), desc.rows);
      return;
    }
    for (std::size_t row = 0; row < rows->size(); ++row)
    {
      const J& line = (*rows)[row];
      if (!line.is_string() or r.view(line).size() > static_cast<std::size_t>(desc.steps))
      {
        r.fail("a row of '%s' should be a text of at most %d steps", e.name.c_str(), desc.steps);
        return;
      }
      for (std::size_t step = 0; step < r.view(line).size(); ++step)
      {
        const char c = r.view(line)[step];
        if (c != 'x' and c != '.')
        {
          r.fail("a step of '%s' should be 'x' or '.'", e.name.c_str());
          return;
        }
        if (c == 'x')
        {
          set_step(part.pattern, e.type, static_cast<int>(step), static_cast<int>(row), true);
        }
      }
    }
  }
  if (const J* const curves = r.find(j, "curves"); curves != nullptr and r.is_object(*curves, "curves"))
  {
    read_curves(r, *curves, song, scene, element);
  }
  const J* const notes = r.array(j, "notes");
  std::int32_t length = part.clip.length;
  r.number(j, "length", 1, kMaxTicks, length);
  if (!r.status.ok() or (notes == nullptr and length == part.clip.length))
  {
    return;
  }
  const auto room = song.notes.subspan(song.note_count);
  const std::size_t count = notes == nullptr ? 0 : notes->size();
  if (count > room.size())
  {
    r.fail("the song has more than the %zu notes there is room for", song.notes.size());
    return;
  }
  for (std::size_t i = 0; i < count; ++i)
  {
    const J& n = (*notes)[i];
    if (!n.is_array() or n.size() != 4)
    {
      r.fail("a note of '%s' should be its start, length, pitch and velocity", e.name.c_str());
      return;
    }
    double v[4] = {};
    r.number(n[0], "start", 0, kMaxTicks, true, v[0]);
    r.number(n[1], "length", 1, kMaxTicks, true, v[1]);
    r.number(n[2], "pitch", 0, 127, true, v[2]);
    r.number(n[3], "velocity", 1, 127, true, v[3]);
    room[i] = Note{
      static_cast<std::int32_t>(v[0]),
      static_cast<std::int32_t>(v[1]),
      static_cast<std::uint8_t>(v[2]),
      static_cast<std::uint8_t>(v[3])};
  }
  if (r.status.ok())
  {
    r.status = commit_notes(song, scene, element, count, length);
  }
}

template <typename J> void read_scene(Reader<J>& r, const J& j, Song& song, std::size_t scene)
{
  Name name;
  if (!r.is_object(j, "scenes"))
  {
    return;
  }
  r.name(j, "name", name);
  if (!r.status.ok())
  {
    return;
  }
  if (scene == 0 and !name.empty())
  {
    song.scenes[0] = name;
  }
  else if (Status s = add_scene(song, name.view()); !s.ok())
  {
    r.status = s;
    return;
  }
  const J* const parts = r.find(j, "parts");
  if (parts == nullptr or !r.is_object(*parts, "parts"))
  {
    return;
  }
  for (auto it = parts->begin(); it != parts->end(); ++it)
  {
    if (const auto& key = it.key(); find_element(song, {key.data(), key.size()}) == kNoElement)
    {
      r.fail("the scene '%s' has a part for '%s', which there is not", name.c_str(), key.c_str());
      return;
    }
  }
  // In the order that their notes are kept in, which an object is not
  for (std::size_t e = 0; e < song.element_count and r.status.ok(); ++e)
  {
    if (const J* const part = r.find(*parts, song.elements[e].name.c_str()); part != nullptr)
    {
      read_part(r, *part, song, scene, e);
    }
  }
}

/// How far a range goes, both ends of which there have to be
template <typename J> void read_range(Reader<J>& r, const J& j, double min, double max, float& from, float& to)
{
  r.need(j, "from");
  r.need(j, "to");
  r.number(j, "from", min, max, from);
  r.number(j, "to", min, max, to);
}

/// Which parameter of which element something drives. Null if there is no such one.
template <typename J>
const ParamDesc*
read_driven(Reader<J>& r, const J& j, const Song& song, const char* what, std::uint8_t& e, std::uint8_t& p)
{
  Name element;
  Name param;
  r.name(j, "element", element);
  r.name(j, "param", param);
  if (!r.status.ok())
  {
    return nullptr;
  }
  const std::size_t at = find_element(song, element.view());
  const int found = at == kNoElement ? -1 : find_param(song.elements[at].type, param.view());
  if (found < 0)
  {
    r.fail("a %s drives the '%s' of '%s', which there is not", what, param.c_str(), element.c_str());
    return nullptr;
  }
  e = static_cast<std::uint8_t>(at);
  p = static_cast<std::uint8_t>(found);
  return &describe(song.elements[at].type).params[p];
}

template <typename J> void read_wave(Reader<J>& r, const J& j, Song& song)
{
  if (!r.is_object(j, "waves"))
  {
    return;
  }
  ParamWave w;
  const ParamDesc* const desc = read_driven(r, j, song, "wave", w.element, w.param);
  if (desc == nullptr)
  {
    return;
  }
  if (find_wave(song, w.element, w.param) != nullptr)
  {
    r.fail("two waves drive the '%s' of '%s'", desc->name, song.elements[w.element].name.c_str());
    return;
  }
  w.shape = static_cast<pitch::Shape>(r.one_of(j, "shape", pitch::kShapeNames));
  const double most = static_cast<double>(desc->max - desc->min);
  r.need(j, "amount");
  r.need(j, "beats");
  r.number(j, "amount", -most, most, w.amount);
  r.number(j, "beats", kMinWaveBeats, kMaxWaveBeats, w.beats);
  if (r.status.ok())
  {
    r.status = set_wave(song, w);
  }
}

template <typename J> void read_modulation(Reader<J>& r, const J& j, Song& song)
{
  if (!r.is_object(j, "modulations"))
  {
    return;
  }
  Modulation m;
  m.signal = read_signal(r, j);
  const ParamDesc* const driven = read_driven(r, j, song, "signal", m.element, m.param);
  if (driven == nullptr)
  {
    return;
  }
  const ParamDesc& desc = *driven;
  if (find_modulation(song, m.element, m.param) != nullptr)
  {
    r.fail("two signals drive the '%s' of '%s'", desc.name, song.elements[m.element].name.c_str());
    return;
  }
  read_range(r, j, desc.min, desc.max, m.from, m.to);
  if (r.status.ok())
  {
    r.status = set_modulation(song, m);
  }
}

template <typename J> void read_scene_rule(Reader<J>& r, const J& j, Song& song)
{
  if (!r.is_object(j, "scene_rules"))
  {
    return;
  }
  SceneRule rule;
  Name scene;
  rule.signal = read_signal(r, j);
  r.name(j, "scene", scene);
  read_range(r, j, 0.0, 1.0, rule.from, rule.to);
  if (!r.status.ok())
  {
    return;
  }
  const std::size_t s = find_scene(song, scene.view());
  if (s == song.scene_count)
  {
    r.fail("a rule is for the scene '%s', which there is not", scene.c_str());
    return;
  }
  rule.scene = static_cast<std::uint8_t>(s);
  r.status = add_scene_rule(song, rule);
}

template <typename J> void read(Reader<J>& r, const J& j, Song& song)
{
  Name format;
  if (!j.is_object())
  {
    r.fail("not a song");
    return;
  }
  r.name(j, "format", format);
  if (!r.status.ok() or !(format == std::string_view{kSongFormat}))
  {
    r.status = Status::error("not a song: its 'format' should be '%s'", kSongFormat);
    return;
  }
  int version = 0;
  r.need(j, "version");
  r.number(j, "version", 1, 1e6, version);
  if (version > kSongVersion)
  {
    r.fail("the song is of version %d, and this can read up to %d", version, kSongVersion);
    return;
  }
  r.name(j, "name", song.name);
  r.number(j, "bpm", 20, 400, song.bpm);
  r.number(j, "beats_per_bar", 1, 16, song.beats_per_bar);
  r.number(j, "seed", 0, std::numeric_limits<std::uint32_t>::max(), song.seed);
  if (const J* const key = r.find(j, "key"); key != nullptr and r.is_object(*key, "key"))
  {
    song.key.root = static_cast<std::uint8_t>(r.one_of(*key, "root", kPitchNames));
    song.key.scale = static_cast<Scale>(r.one_of(*key, "scale", kScaleNames));
  }
  if (const J* const once = r.find(j, "one_shot"); once != nullptr and r.is_object(*once, "one_shot"))
  {
    song.one_shot = true;
    r.number(*once, "length", 1, kMaxTicks, song.length);
    r.number(*once, "variants", 1, 64, song.variants);
    r.number(*once, "vary_pitch", 0, 12, song.vary_pitch);
    r.number(*once, "vary_level", 0, 1, song.vary_level);
  }
  if (const J* const elements = r.array(j, "elements"); elements != nullptr)
  {
    for (std::size_t i = 0; i < elements->size() and r.status.ok(); ++i)
    {
      read_element(r, (*elements)[i], song);
    }
  }
  if (const J* const wires = r.array(j, "wires"); wires != nullptr)
  {
    for (std::size_t i = 0; i < wires->size() and r.status.ok(); ++i)
    {
      const J& w = (*wires)[i];
      if (!w.is_array() or w.size() != 2 or !w[0].is_string() or !w[1].is_string())
      {
        r.fail("a wire should be the names of the two elements it joins");
        return;
      }
      const std::size_t from = find_element(song, r.view(w[0]));
      const std::size_t to = find_element(song, r.view(w[1]));
      if (from == kNoElement or to == kNoElement)
      {
        r.fail("a wire goes from or to '%s', which there is not", Name{r.view(w[from == kNoElement ? 0 : 1])}.c_str());
        return;
      }
      r.status = connect(song, from, to);
    }
  }
  if (const J* const scenes = r.array(j, "scenes"); scenes != nullptr)
  {
    for (std::size_t i = 0; i < scenes->size() and r.status.ok(); ++i)
    {
      read_scene(r, (*scenes)[i], song, i);
    }
  }
  if (const J* const modulations = r.array(j, "modulations"); modulations != nullptr)
  {
    for (std::size_t i = 0; i < modulations->size() and r.status.ok(); ++i)
    {
      read_modulation(r, (*modulations)[i], song);
    }
  }
  if (const J* const waves = r.array(j, "waves"); waves != nullptr)
  {
    for (std::size_t i = 0; i < waves->size() and r.status.ok(); ++i)
    {
      read_wave(r, (*waves)[i], song);
    }
  }
  if (const J* const rules = r.array(j, "scene_rules"); rules != nullptr)
  {
    for (std::size_t i = 0; i < rules->size() and r.status.ok(); ++i)
    {
      read_scene_rule(r, (*rules)[i], song);
    }
  }
}

template <typename J> [[nodiscard]] J write_part(const Song& song, std::size_t scene, std::size_t element)
{
  J j = J::object();
  const Part& part = song.parts[scene][element];
  const ElementDesc& desc = describe(song.elements[element].type);
  if (part.muted)
  {
    j["muted"] = true;
  }
  if (!part.pattern.empty())
  {
    // As many steps as are played, and any more that are set
    int steps = static_cast<int>(
      song.elements[element].params[static_cast<std::size_t>(find_param(song.elements[element].type, "length"))]);
    for (int s = steps; s < desc.steps; ++s)
    {
      steps = part.pattern.steps[static_cast<std::size_t>(s)] != 0 ? s + 1 : steps;
    }
    J rows = J::array();
    for (int row = 0; row < desc.rows; ++row)
    {
      char line[kMaxSteps];
      for (int s = 0; s < steps; ++s)
      {
        line[s] = part.pattern.test(s, row) ? 'x' : '.';
      }
      rows.push_back(text<J>({line, static_cast<std::size_t>(steps)}));
    }
    j["steps"] = std::move(rows);
  }
  if (part.clip.count != 0 or part.clip.length != Clip{}.length)
  {
    J notes = J::array();
    for (const Note& n : notes_of(song, scene, element))
    {
      J note = J::array();
      note.push_back(n.start);
      note.push_back(n.length);
      note.push_back(n.pitch);
      note.push_back(n.velocity);
      notes.push_back(std::move(note));
    }
    j["length"] = part.clip.length;
    j["notes"] = std::move(notes);
  }
  J curves = J::object();
  for (const ParamCurve& c : song.all_curves())
  {
    if (c.scene != scene or c.element != element)
    {
      continue;
    }
    J points = J::array();
    for (const CurvePoint& p : points_of(song, c))
    {
      J point = J::array();
      point.push_back(p.tick);
      point.push_back(shortest(p.value));
      points.push_back(std::move(point));
    }
    J curve = J::object();
    curve["length"] = c.length;
    curve["points"] = std::move(points);
    if (c.second)
    {
      // The first is there, as it comes before
      curve["signal"] = describe(c.signal).name;
      curves[desc.params[c.param].name]["second"] = std::move(curve);
      continue;
    }
    curves[desc.params[c.param].name] = std::move(curve);
  }
  if (!curves.empty())
  {
    j["curves"] = std::move(curves);
  }
  return j;
}

}  // namespace json_detail

/// Replaces <code>song</code>, which has to have been created. It is empty if this fails.
template <typename J> Status from_json(const J& j, Song& song)
{
  clear(song);
  json_detail::Reader<J> r;
  json_detail::read(r, j, song);
  if (!r.status.ok())
  {
    clear(song);
  }
  return r.status;
}

template <typename J> [[nodiscard]] J to_json(const Song& song)
{
  using json_detail::shortest;
  using json_detail::text;
  J j = J::object();
  j["format"] = kSongFormat;
  j["version"] = version_of(song);
  j["name"] = text<J>(song.name.view());
  j["bpm"] = shortest(song.bpm);
  j["beats_per_bar"] = song.beats_per_bar;
  j["seed"] = song.seed;
  J key = J::object();
  key["root"] = kPitchNames[song.key.root];
  key["scale"] = kScaleNames[static_cast<std::size_t>(song.key.scale)];
  j["key"] = std::move(key);
  if (song.one_shot)
  {
    J once = J::object();
    once["length"] = song.length;
    once["variants"] = song.variants;
    once["vary_pitch"] = shortest(song.vary_pitch);
    once["vary_level"] = shortest(song.vary_level);
    j["one_shot"] = std::move(once);
  }
  J elements = J::array();
  for (const Element& e : song.all_elements())
  {
    const ElementDesc& desc = describe(e.type);
    J element = J::object();
    element["name"] = text<J>(e.name.view());
    element["type"] = desc.name;
    J params = J::object();
    for (std::size_t p = 0; p < desc.params.size(); ++p)
    {
      params[desc.params[p].name] = shortest(e.params[p]);
    }
    element["params"] = std::move(params);
    J position = J::array();
    position.push_back(shortest(e.x));
    position.push_back(shortest(e.y));
    element["position"] = std::move(position);
    elements.push_back(std::move(element));
  }
  j["elements"] = std::move(elements);
  J wires = J::array();
  for (const Wire& w : song.all_wires())
  {
    J wire = J::array();
    wire.push_back(text<J>(song.elements[w.from].name.view()));
    wire.push_back(text<J>(song.elements[w.to].name.view()));
    wires.push_back(std::move(wire));
  }
  j["wires"] = std::move(wires);
  J scenes = J::array();
  for (std::size_t s = 0; s < song.scene_count; ++s)
  {
    J parts = J::object();
    for (std::size_t e = 0; e < song.element_count; ++e)
    {
      if (J part = json_detail::write_part<J>(song, s, e); !part.empty())
      {
        parts[song.elements[e].name.c_str()] = std::move(part);
      }
    }
    J scene = J::object();
    scene["name"] = text<J>(song.scenes[s].view());
    scene["parts"] = std::move(parts);
    scenes.push_back(std::move(scene));
  }
  j["scenes"] = std::move(scenes);
  if (song.modulation_count > 0)
  {
    J modulations = J::array();
    for (const Modulation& m : song.all_modulations())
    {
      const Element& e = song.elements[m.element];
      J modulation = J::object();
      modulation["signal"] = describe(m.signal).name;
      modulation["element"] = text<J>(e.name.view());
      modulation["param"] = describe(e.type).params[m.param].name;
      modulation["from"] = shortest(m.from);
      modulation["to"] = shortest(m.to);
      modulations.push_back(std::move(modulation));
    }
    j["modulations"] = std::move(modulations);
  }
  if (song.wave_count > 0)
  {
    J waves = J::array();
    for (const ParamWave& w : song.all_waves())
    {
      const Element& e = song.elements[w.element];
      J wave = J::object();
      wave["element"] = text<J>(e.name.view());
      wave["param"] = describe(e.type).params[w.param].name;
      wave["shape"] = pitch::kShapeNames[static_cast<std::size_t>(w.shape)];
      wave["amount"] = shortest(w.amount);
      wave["beats"] = shortest(w.beats);
      waves.push_back(std::move(wave));
    }
    j["waves"] = std::move(waves);
  }
  if (song.scene_rule_count > 0)
  {
    J rules = J::array();
    for (const SceneRule& r : song.all_scene_rules())
    {
      J rule = J::object();
      rule["signal"] = describe(r.signal).name;
      rule["from"] = shortest(r.from);
      rule["to"] = shortest(r.to);
      rule["scene"] = text<J>(song.scenes[r.scene].view());
      rules.push_back(std::move(rule));
    }
    j["scene_rules"] = std::move(rules);
  }
  return j;
}

/// Appends a song's JSON as text to be read and compared by people: a line for each note, row and parameter list
template <typename J> void print(const J& j, typename J::string_t& out, int indent = 0)
{
  // Whatever holds nothing that holds anything
  bool flat = true;
  for (const J& child : j)
  {
    flat = flat and !child.is_structured();
  }
  const bool rows = j.is_array() and !j.empty() and j.front().is_string() and indent > 4;
  if (!j.is_structured() or j.empty() or (flat and !rows and indent > 0))
  {
    out += j.dump();
    return;
  }
  const auto line = [&out](int depth) {
    out += '\n';
    out.append(static_cast<std::size_t>(2 * depth), ' ');
  };
  const char* separator = j.is_object() ? "{" : "[";
  for (auto it = j.begin(); it != j.end(); ++it)
  {
    out += separator;
    separator = ",";
    line(indent + 1);
    if (j.is_object())
    {
      out += J(it.key()).dump();
      out += ": ";
    }
    print(*it, out, indent + 1);
  }
  line(indent);
  out += j.is_object() ? '}' : ']';
  if (indent == 0)
  {
    out += '\n';
  }
}

}  // namespace lvl::sound
