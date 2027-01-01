/**
 * @copyright 2026-present Brian Cairl
 *
 * @file device.cpp
 */

// C++ Standard Library
#include <cstdio>
#include <new>

// Emscripten
#if defined(__EMSCRIPTEN__)
#include <emscripten.h>
#endif

// miniaudio (its implementation is in miniaudio.cpp)
#include <miniaudio.h>

// LVL
#include "lvl/sound/device.hpp"
#include "lvl/sound/soundfont.hpp"

namespace lvl::sound
{

struct Device
{
  ma_context context;
  ma_device device;
  DeviceMode mode = DeviceMode::kSystem;
  RenderDevice render = nullptr;
  void* user = nullptr;
  bool context_open = false;
  bool device_open = false;
  bool running = false;
  char problem[256] = {};
};

namespace
{

/// One of the function pointers a third-party API asks for
void device_callback(ma_device* device, void* out, [[maybe_unused]] const void* in, ma_uint32 frames)
{
  const auto& d = *static_cast<const Device*>(device->pUserData);
  d.render(d.user, {static_cast<float*>(out), 2 * static_cast<std::size_t>(frames)});
}

bool fail(Device& d, const char* what, ma_result result)
{
  std::snprintf(d.problem, sizeof(d.problem), "%s: %s", what, ma_result_description(result));
  return false;
}

#if defined(__EMSCRIPTEN__)
// clang-format off: what is in here is JavaScript, which it would take `=>` apart in
/// A page may only make itself heard once something has been done to it. miniaudio waits for a click, and a game may
/// well be started with a key.
void listen_for_keys()
{
  EM_ASM({
    if (!window.lvlSoundListens) {
      window.lvlSoundListens = true;
      window.addEventListener('keydown', () => {
        for (const device of window.miniaudio?.devices ?? []) {
          if (device?.webaudio?.state === 'suspended' && device.state === window.miniaudio.device_state.started) {
            device.webaudio.resume();
          }
        }
      }, true);
    }
  });
}
// clang-format on
#endif

bool open(Device& d)
{
  constexpr ma_backend kNull = ma_backend_null;
  const bool silent = d.mode == DeviceMode::kSilent;
  if (const auto r = ma_context_init(silent ? &kNull : nullptr, silent ? 1 : 0, nullptr, &d.context); r != MA_SUCCESS)
  {
    return fail(d, "the sound system would not open", r);
  }
  d.context_open = true;
  // The backend of last resort takes sound and drops it, which is not to be mistaken for a device that is turned down
  if (!silent and d.context.backend == ma_backend_null)
  {
    return fail(d, "this machine has no sound system that is running", MA_NO_BACKEND);
  }
  ma_device_config config = ma_device_config_init(ma_device_type_playback);
  config.playback.format = ma_format_f32;
  config.playback.channels = 2;
  config.sampleRate = static_cast<ma_uint32>(kSampleRate);
  config.dataCallback = device_callback;
  config.pUserData = &d;
  if (const auto r = ma_device_init(&d.context, &config, &d.device); r != MA_SUCCESS)
  {
    return fail(d, "there is no sound device to play on", r);
  }
  d.device_open = true;
#if defined(__EMSCRIPTEN__)
  listen_for_keys();
#endif
  return true;
}

}  // namespace

std::size_t device_bytes() { return sizeof(Device) + alignof(Device); }

Device* make_device(Arena& arena, DeviceMode mode, RenderDevice render, void* user)
{
  void* const block = allocate_bytes(arena, sizeof(Device), alignof(Device));
  if (block == nullptr)
  {
    return nullptr;
  }
  auto* const d = ::new (block) Device{};
  d->mode = mode;
  d->render = render;
  d->user = user;
  return d;
}

bool start(Device& d)
{
  if (d.running or d.problem[0] != '\0')
  {
    return d.running;
  }
  if (!d.device_open and !open(d))
  {
    return false;
  }
  if (const auto r = ma_device_start(&d.device); r != MA_SUCCESS)
  {
    return fail(d, "the sound device would not start", r);
  }
  d.running = true;
  return true;
}

void stop(Device& d)
{
  if (d.running)
  {
    ma_device_stop(&d.device);
    d.running = false;
  }
}

void close(Device& d)
{
  if (d.device_open)
  {
    ma_device_uninit(&d.device);
  }
  if (d.context_open)
  {
    ma_context_uninit(&d.context);
  }
  d.device_open = d.context_open = d.running = false;
}

bool is_running(const Device& d) { return d.running; }

const char* name(const Device& d) { return d.device_open ? d.device.playback.name : ""; }

const char* problem(const Device& d) { return d.problem; }

}  // namespace lvl::sound
