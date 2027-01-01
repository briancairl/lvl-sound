/**
 * @copyright 2026-present Brian Cairl
 *
 * @file device.hpp
 *
 * What sound is heard from: the machine's own device, asking for samples from a thread of its own.
 *
 * In a browser there is no such thread: it asks from the page's, between frames, and is silent until the page has been
 * clicked on or a key was pressed.
 */
#pragma once

// C++ Standard Library
#include <cstddef>
#include <cstdint>
#include <span>

// LVL
#include "lvl/sound/memory.hpp"

namespace lvl::sound
{

/// Renders the next of everything into <code>frames</code>, left and right in turn at kSampleRate, in place of what is
/// there. On the device's thread, which must not be kept waiting.
using RenderDevice = void (*)(void* user, std::span<float> frames);

enum class DeviceMode : std::uint8_t
{
  kSystem,
  /// A thread that takes sound at the pace a device would, and drops it
  kSilent,
};

/// Its insides are device.cpp's
struct Device;

/// What make_device takes, and what it may lose to alignment
[[nodiscard]] std::size_t device_bytes();

/// Opens nothing yet. Null if there is no room. To be closed before <code>arena</code> or <code>user</code> go.
[[nodiscard]] Device* make_device(Arena& arena, DeviceMode mode, RenderDevice render, void* user);

/// Has it run, opening it if it has not been. False, once and for all, if it cannot: see problem.
bool start(Device& device);

/// Has it rest, until it is started again. Waits for what it is rendering, so not under a lock that rendering takes.
void stop(Device& device);

/// Gives it back. Waits as stop does.
void close(Device& device);

[[nodiscard]] bool is_running(const Device& device);

/// What the machine calls it, or nothing if it was never opened
[[nodiscard]] const char* name(const Device& device);

/// Why it cannot be played on, or nothing if it can be
[[nodiscard]] const char* problem(const Device& device);

}  // namespace lvl::sound
