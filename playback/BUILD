load("@rules_cc//cc:cc_library.bzl", "cc_library")
load("@rules_cc//cc:cc_test.bzl", "cc_test")
load("//bazel:copts.bzl", "LVL_SOUND_COPTS")

# What //sound leaves to whoever uses it: recorded sounds, and a device to play on. A library of its own, so that
# rendering songs takes neither.
cc_library(
    name = "playback",
    srcs = [
        "src/device.cpp",
        "src/miniaudio.cpp",
        "src/recording.cpp",
        "src/vorbis_heap.hpp",
    ],
    hdrs = [
        "include/lvl/sound/device.hpp",
        "include/lvl/sound/recording.hpp",
    ],
    copts = LVL_SOUND_COPTS,
    implementation_deps = [
        "@miniaudio",
        "@stb//:vorbis",
    ],
    strip_include_prefix = "include",
    visibility = ["//visibility:public"],
    deps = ["//sound"],
)

cc_test(
    name = "playback_test",
    size = "small",
    srcs = ["test/playback_test.cpp"],
    copts = LVL_SOUND_COPTS,
    data = ["//sound:test/data/sine.ogg"],
    deps = [
        ":playback",
        "//sound",
        "@googletest//:gtest_main",
    ],
)
