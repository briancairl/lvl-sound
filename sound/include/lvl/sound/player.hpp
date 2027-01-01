/**
 * @copyright 2026-present Brian Cairl
 *
 * @file player.hpp
 *
 * Plays songs. A player allocates only when it is opened, and is for one thread at a time: whichever renders is
 * the one to call the rest.
 */
#pragma once

// C++ Standard Library
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

// LVL
#include "lvl/sound/game_signal.hpp"
#include "lvl/sound/memory.hpp"
#include "lvl/sound/song.hpp"
#include "lvl/sound/soundfont.hpp"
#include "lvl/sound/status.hpp"

namespace lvl::sound
{

/// Samples rendered at a time
inline constexpr std::size_t kBlockSize = 64;

struct Voice
{
  enum class Stage : std::uint8_t
  {
    kOff,
    kAttack,
    kDecay,
    kRelease
  };

  Stage stage = Stage::kOff;
  std::uint8_t pitch = 0;
  /// Samples until it is let go
  std::uint32_t remaining = 0;
  float gain = 0.0F;
  float envelope = 0.0F;
  /// Seconds since it began
  float age = 0.0F;
  float noise = 0.0F;
  std::array<float, 2> phase = {};
};

/// A note on its way to an instrument
struct Onset
{
  /// Sample within the block
  std::uint32_t offset = 0;
  /// Samples until it is let go
  std::uint32_t duration = 0;
  std::uint8_t pitch = 0;
  std::uint8_t velocity = 0;
};

/// What an element puts out in a block
struct Signal
{
  std::array<float, kBlockSize> left = {};
  std::array<float, kBlockSize> right = {};
  std::array<Onset, 32> notes = {};
  std::size_t note_count = 0;
};

/// What an element keeps between blocks. Which of it is used depends on the element.
struct ElementState
{
  std::array<Voice, 12> voices = {};
  std::array<float, 2> filter = {};
  std::uint32_t noise = 1;

  /// The notes a sampler or arpeggiator is holding
  std::array<Onset, 32> held = {};
  std::size_t held_count = 0;
  Sampler sampler;
  /// The step at which the arpeggiator's notes began
  std::int64_t first_step = 0;
  bool restart = true;
  /// Where a random walk has got to, at which step of it, and by which seed
  std::int64_t walked = -1;
  int degree = 0;
  float walk_seed = 0.0F;
  int bank = -1;
  int program = -1;

  /// Echoes, left and right. The size of each is a power of two.
  std::array<std::span<float>, 2> lines;
  std::uint32_t write = 0;
  std::array<std::array<float, 4>, 2> damping = {};
  /// How far into its wave a vibrato is, and by how many samples it swings; below 0 until it has begun
  float turn = 0.0F;
  float swing = -1.0F;
  /// How many samples ago what a changed pitch reads was written, and the same of what it is fading from, for so many
  /// samples more
  float age = 0.0F;
  float old_age = 0.0F;
  std::uint32_t fading = 0;

  /// What its waves and curves add to its parameters, which takes a moment to follow a jump
  Params added = {};
  /// What its parameters were as the last block ended
  Params was = {};
};

struct Player
{
  const Song* song = nullptr;
  double tick = 0.0;
  float bpm = 120.0F;
  /// Where it is, and where it goes at the next bar unless a rule has it go somewhere else
  std::size_t scene = 0;
  std::size_t queued = 0;
  /// Whether the song's rules for its scenes count. An editor playing one scene over and over has them not.
  bool follow_rules = true;
  /// The rule that held as the last bar began, or <code>kNoRule</code>
  static constexpr std::size_t kNoRule = kMaxSceneRules;
  std::size_t rule = kNoRule;
  /// What the game last said, and how far each has got on its way there: a parameter that jumped would click
  GameSignals said = default_game_signals();
  GameSignals now = default_game_signals();
  /// Whether nothing has been heard yet that a jump would be heard against
  bool may_jump = true;
  /// How this variant differs from the song as written: which it is, semitones, and volume
  std::uint32_t variant = 0;
  float transpose = 0.0F;
  float level = 1.0F;

  std::span<ElementState> states;
  std::span<Signal> signals;
  /// Elements, each after all it listens to
  std::array<std::uint8_t, kMaxElements> order = {};

  /// Rendered and not yet taken, left and right in turn
  std::array<float, 2 * kBlockSize> block = {};
  std::size_t taken = kBlockSize;
  /// Samples for which there has been nothing to hear
  std::size_t silence = 0;
  /// Samples of silence after which no echo is still to come
  std::size_t longest_echo = 0;
  bool skipping = false;
  /// Notes that came at once in too great a number to play
  std::size_t dropped = 0;
};

/// How much of an arena a player of the song needs, not counting its samplers
[[nodiscard]] std::size_t player_bytes(const Song& song);

/**
 * @brief Makes a player of a song, at its first beat
 *
 * The song's parameters, waves, curves, patterns and notes may change while it is played, as long as nothing is being
 * rendered. Its elements, wires and the length of its delays may not: they need a new player.
 *
 * @param font  what its soundfont elements play, which are silent without one
 */
Status open(Player& player, const Song& song, const Soundfont* font, Arena& arena);

/// Gives its samplers back to the font. Its memory is the arena's.
void close(Player& player);

/// Adds the next of the song to <code>out</code>, which is left and right in turn, <code>gain</code> times as loud
void render(Player& player, std::span<float> out, float gain = 1.0F);

/// Moves on without rendering, so that a song which cannot be heard keeps its place. What was sounding is cut off.
void skip(Player& player, std::size_t frames);

/// Back to the first beat, with nothing sounding
void rewind(Player& player);

/// Tells it what is happening in the game. Parameters take a moment to follow, and scenes until the next bar.
void set_signals(Player& player, const GameSignals& signals);

/// The scene that it would play next if a bar began now
[[nodiscard]] std::size_t next_scene(const Player& player);

/// Changes scene at the next bar, or at once if at the start of one. A rule that holds comes before it.
void queue_scene(Player& player, std::size_t scene);

/// Goes back to the start of another way of playing the song: see <code>Song::variants</code>. The first is as written.
void set_variant(Player& player, int variant);

/// Whether a one-shot has rung out. Never true of another song.
[[nodiscard]] bool finished(const Player& player);

/// Renders a one-shot from its start until it has rung out or <code>out</code> is full, and gives the frames it took
std::size_t render_one_shot(Player& player, int variant, std::span<float> out);

[[nodiscard]] double beats(const Player& player);

/// To 16 bits, for a sound device or file
void to_samples(std::span<const float> in, std::span<std::int16_t> out);

}  // namespace lvl::sound
