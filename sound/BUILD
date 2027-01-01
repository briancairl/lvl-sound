load("@rules_cc//cc:cc_library.bzl", "cc_library")
load("@rules_cc//cc:cc_test.bzl", "cc_test")
load("//bazel:copts.bzl", "LVL_SOUND_COPTS")

# A plain tone, for //playback's tests as well
exports_files(["test/data/sine.ogg"])

cc_library(
    name = "sound",
    srcs = [
        "src/element.cpp",
        "src/memory.cpp",
        "src/midi.cpp",
        "src/midi_player.cpp",
        "src/music.cpp",
        "src/player.cpp",
        "src/song.cpp",
        "src/soundfont.cpp",
    ],
    hdrs = glob(["include/lvl/sound/*.hpp"]),
    copts = LVL_SOUND_COPTS,
    implementation_deps = [
        "@stb//:vorbis",
        "@tiny_sound_font",
    ],
    strip_include_prefix = "include",
    visibility = ["//visibility:public"],
)

[
    cc_test(
        name = name + "_test",
        size = "small",
        srcs = [
            "test/fixtures.hpp",
            "test/%s_test.cpp" % name,
        ],
        copts = LVL_SOUND_COPTS,
        data = ["test/data/sine.ogg"],
        deps = [
            ":sound",
            "@googletest//:gtest_main",
            "@nlohmann_json//:json",
        ],
    )
    for name in [
        "automation",
        "dynamics",
        "json",
        "memory",
        "midi",
        "pitch",
        "player",
        "song",
        "soundfont",
    ]
]
