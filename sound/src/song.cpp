/**
 * @copyright 2026-present Brian Cairl
 *
 * @file song.cpp
 */

// C++ Standard Library
#include <algorithm>
#include <cstdio>
#include <tuple>

// LVL
#include "lvl/sound/assert.hpp"
#include "lvl/sound/song.hpp"

namespace lvl::sound
{
namespace
{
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
  song = Song{};
  song.notes = notes;
  return {};
}

void clear(Song& song)
{
  const auto notes = song.notes;
  song = Song{};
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
  song.elements[song.element_count] = Element{.name = name, .type = type, .params = default_params(type)};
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
