load("@rules_cc//cc:cc_library.bzl", "cc_library")

# Included as a source by //sound (sound/src/tsf.cpp), which renames what it exports.
cc_library(
    name = "vorbis",
    includes = ["."],
    textual_hdrs = ["stb_vorbis.c"],
    visibility = ["//visibility:public"],
)
