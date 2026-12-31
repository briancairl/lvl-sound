/**
 * @copyright 2026-present Brian Cairl
 *
 * @file song.hpp
 *
 * A song as it is written down: elements, the wires between them, and scenes, which are what each element
 * plays in each part of the song. What happens in a game may drive its parameters and choose its scenes. A sound effect
 * is a song too, one that ends (<code>Song::one_shot</code>).
 */
#pragma once

// C++ Standard Library
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

// LVL
#include "lvl/sound/element.hpp"
#include "lvl/sound/game_signal.hpp"
#include "lvl/sound/memory.hpp"
#include "lvl/sound/music.hpp"
#include "lvl/sound/name.hpp"
#include "lvl/sound/status.hpp"

namespace lvl::sound
{

inline constexpr std::size_t kMaxElements = 48;
inline constexpr std::size_t kMaxWires = 96;
inline constexpr std::size_t kMaxScenes = 8;
inline constexpr std::size_t kMaxModulations = 64;
inline constexpr std::size_t kMaxSceneRules = 16;
inline constexpr std::int32_t kMaxTicks = 1 << 28;

/// An element that is not there
inline constexpr std::size_t kNoElement = kMaxElements;

struct Note
{
  /// In ticks
  std::int32_t start = 0;
  std::int32_t length = kTicksPerBeat;
  /// MIDI, 0 to 127
  std::uint8_t pitch = 60;
  /// 1 to 127
  std::uint8_t velocity = 100;

  friend constexpr bool operator==(const Note&, const Note&) = default;
};

/// What a piano roll plays: a run of <code>Song::notes</code>, looped every <code>length</code> ticks
struct Clip
{
  std::uint32_t first = 0;
  std::uint32_t count = 0;
  std::int32_t length = 16 * kTicksPerBeat;
};

/// What one element does in one scene
struct Part
{
  Pattern pattern;
  Clip clip;
  /// Runs, but puts nothing out
  bool muted = false;
};

struct Element
{
  Name name;
  ElementType type = ElementType::kSpeaker;
  Params params = {};
  /// On an editor's canvas, in whatever unit that has
  float x = 0.0F;
  float y = 0.0F;
};

struct Wire
{
  std::uint8_t from = 0;
  std::uint8_t to = 0;

  friend constexpr bool operator==(const Wire&, const Wire&) = default;
};

/// Has a signal of the game's drive a parameter, in place of the value that it has of its own
struct Modulation
{
  GameSignal signal = GameSignal::kRain;
  std::uint8_t element = 0;
  std::uint8_t param = 0;
  /// What the parameter is while the signal is 0, and while it is 1. Either may be the greater.
  float from = 0.0F;
  float to = 1.0F;

  friend constexpr bool operator==(const Modulation&, const Modulation&) = default;
};

/// Has a scene play while a signal is within some range. It is looked at as each bar begins.
struct SceneRule
{
  GameSignal signal = GameSignal::kDanger;
  std::uint8_t scene = 0;
  /// If the first is the greater, it is the range from there up and round to the other: autumn and winter, say
  float from = 0.5F;
  float to = 1.0F;

  friend constexpr bool operator==(const SceneRule&, const SceneRule&) = default;
};

/// Some 25 KiB, not counting its notes: to be kept somewhere, rather than passed about
struct Song
{
  Name name;
  float bpm = 120.0F;
  std::int32_t beats_per_bar = 4;
  Key key;
  std::uint32_t seed = 1;

  /// Plays once and ends, <code>length</code> ticks in or when it has rung out after that
  bool one_shot = false;
  std::int32_t length = kTicksPerBeat;
  /// How many ways a one-shot is rendered, so that hearing it again is not hearing the same
  std::int32_t variants = 1;
  /// How far those are from each other: in semitones either way, and as a part of its volume
  float vary_pitch = 0.0F;
  float vary_level = 0.0F;

  std::array<Element, kMaxElements> elements = {};
  std::size_t element_count = 0;
  std::array<Wire, kMaxWires> wires = {};
  std::size_t wire_count = 0;
  std::array<Name, kMaxScenes> scenes = {"MAIN"};
  std::size_t scene_count = 1;
  /// By scene, then element
  std::array<std::array<Part, kMaxElements>, kMaxScenes> parts = {};

  /// At most one for each parameter
  std::array<Modulation, kMaxModulations> modulations = {};
  std::size_t modulation_count = 0;
  /// The first that holds is the one that counts. While none does, it is the scene that the player was told to play.
  std::array<SceneRule, kMaxSceneRules> scene_rules = {};
  std::size_t scene_rule_count = 0;

  /// Every clip's notes, packed in the order of the scenes and their elements
  std::span<Note> notes;
  std::size_t note_count = 0;

  [[nodiscard]] std::span<const Element> all_elements() const { return std::span{elements}.first(element_count); }
  [[nodiscard]] std::span<const Wire> all_wires() const { return std::span{wires}.first(wire_count); }
  [[nodiscard]] std::span<const Modulation> all_modulations() const
  {
    return std::span{modulations}.first(modulation_count);
  }
  [[nodiscard]] std::span<const SceneRule> all_scene_rules() const
  {
    return std::span{scene_rules}.first(scene_rule_count);
  }
};

/// Makes an empty song with room for so many notes
Status create(Song& song, Arena& arena, std::size_t note_capacity);

/// Back to one empty scene, keeping its room for notes
void clear(Song& song);

/// The same song in memory of its own
Status copy(const Song& from, Song& to);

/// <code>kNoElement</code> if there is none of that name
[[nodiscard]] std::size_t find_element(const Song& song, std::string_view name);

/// Adds an element under a name of its own, and gives its index. <code>kNoElement</code> if the song is full. One that
/// goes by a seed gets one that no other of its type has.
std::size_t add_element(Song& song, ElementType type);

/// Takes its wires, notes and modulations too. The elements after it move up by one.
void remove_element(Song& song, std::size_t element);

/// Fails if the ports do not match, or the wire would close a loop
Status connect(Song& song, std::size_t from, std::size_t to);

/// False if there was no such wire
bool disconnect(Song& song, std::size_t from, std::size_t to);

/// <code>Song::scene_count</code> if there is none of that name
[[nodiscard]] std::size_t find_scene(const Song& song, std::string_view name);

/// Adds a scene, in which nothing plays or, if there is room for its notes, what does in <code>like</code>
Status add_scene(Song& song, std::string_view name, const std::size_t* like = nullptr);

/// Takes the rules for it too. The scenes after it move up by one. A song keeps its last scene.
void remove_scene(Song& song, std::size_t scene);

/// What drives a parameter, or null
[[nodiscard]] const Modulation* find_modulation(const Song& song, std::size_t element, std::size_t param);

/// Has a signal drive a parameter, instead of whatever did. Fails if there is no such parameter, it cannot be that, or
/// there is no room.
Status set_modulation(Song& song, const Modulation& modulation);

/// False if nothing drove it
bool remove_modulation(Song& song, std::size_t element, std::size_t param);

/// Adds a rule after those there are
Status add_scene_rule(Song& song, const SceneRule& rule);

void remove_scene_rule(Song& song, std::size_t rule);

/// Whether a signal of this value is within a rule's range, or no further than <code>margin</code> outside it
[[nodiscard]] bool holds(const SceneRule& rule, float value, float margin = 0.0F);

[[nodiscard]] std::span<const Note> notes_of(const Song& song, std::size_t scene, std::size_t element);

/// Replaces what a piano roll plays in a scene, putting it in order. <code>notes</code> may not be some of the song's
/// own. Fails, changing nothing, if there is no room or a note cannot be played.
Status set_notes(Song& song, std::size_t scene, std::size_t element, std::span<const Note> notes, std::int32_t length);

/// The same for <code>count</code> notes which have been written past the end of the song's own, where there is no need
/// for memory to gather them in. Nothing after the clip, in the order of the scenes and their elements, may have notes.
Status commit_notes(Song& song, std::size_t scene, std::size_t element, std::size_t count, std::int32_t length);

}  // namespace lvl::sound
