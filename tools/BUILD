load("@emsdk//emscripten_toolchain:wasm_rules.bzl", "wasm_cc_binary")
load("@rules_cc//cc:cc_binary.bzl", "cc_binary")
load("//bazel:copts.bzl", "LVL_SOUND_COPTS")

cc_binary(
    name = "render",
    srcs = ["render.cpp"],
    copts = LVL_SOUND_COPTS,
    linkopts = select({
        "@platforms//os:emscripten": [
            "-sALLOW_MEMORY_GROWTH=1",
            "-sNODERAWFS=1",
            # A Song is some 24 KiB, and the default is 64
            "-sSTACK_SIZE=1MB",
        ],
        "//conditions:default": [],
    }),
    deps = [
        "//sound",
        "@nlohmann_json//:json",
    ],
)

# `bazel build //tools:render_web`, then `node bazel-bin/tools/web/render.js`: that the library builds for
# WebAssembly, and how fast it is there
wasm_cc_binary(
    name = "render_web",
    cc_target = ":render",
    outputs = [
        "web/render.js",
        "web/render.wasm",
    ],
    tags = ["manual"],
)
