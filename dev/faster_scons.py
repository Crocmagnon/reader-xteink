"""
PlatformIO pre-build script: caches for results that PlatformIO and SCons compute again thousands of times.

With nothing to compile, they take most of the build time (docs/reader-xteink/decisions/2026-12-30-faster-noop-build.md).
Nothing is kept on disk or from one build to the next: which files are scanned and rebuilt does not change.
"""

import functools
import os

from SCons.Node.FS import FileFinder

Import("env")  # noqa: F821 -- provided by PlatformIO

piolib = env.GetLibBuilders.method.__globals__  # noqa: F821 -- SCons loads this tool outside sys.path
LibBuilderBase = piolib["LibBuilderBase"]
PlatformIOLibBuilder = piolib["PlatformIOLibBuilder"]

build = LibBuilderBase.build
get_include_dirs = PlatformIOLibBuilder.get_include_dirs
filedir_lookup = FileFinder.filedir_lookup
realpath = functools.cache(os.path.realpath)
include_dirs = {}
directories = {}


def build_once(self):
    # PlatformIO walks the whole dependency tree of a library each time another one depends on it. After the first
    # visit that adds nothing. The project itself is marked as built before its first visit.
    if self.is_built and not isinstance(self, piolib["ProjectAsLibBuilder"]):
        return []
    return build(self)


def is_common_builder(self, root_path, child_path):
    return (
        root_path == child_path
        or child_path.startswith(root_path + os.sep)
        or realpath(child_path).startswith(realpath(root_path) + os.sep)
    )


def cached_include_dirs(self):
    # CPPPATH is the only input that changes during a build.
    key = (self, tuple(self.env.get("CPPPATH", [])))
    if key not in include_dirs:
        include_dirs[key] = get_include_dirs(self)
    return list(include_dirs[key])


def cached_filedir_lookup(self, p, fd=None):
    # The directory `fd` of an `#include <fd/file.h>` in the include directory `p`.
    key = (p, fd or self.default_filedir)
    if key not in directories:
        directories[key] = filedir_lookup(self, p, fd)
    return directories[key]


LibBuilderBase.build = build_once
LibBuilderBase.is_common_builder = is_common_builder
PlatformIOLibBuilder.get_include_dirs = cached_include_dirs
FileFinder.filedir_lookup = cached_filedir_lookup
