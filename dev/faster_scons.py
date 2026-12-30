"""
PlatformIO pre-build script: skips or caches work that PlatformIO and SCons repeat thousands of times.

With nothing to compile, they take most of the build time (docs/reader-xteink/decisions/2026-12-30-faster-noop-build.md).
Nothing is kept on disk or from one build to the next. The caches assume that no directory or symbolic link changes
during a build, and that the functions replaced here are those of the pinned PlatformIO version.
"""

import functools
import os

from SCons.Environment import Base
from SCons.Node.FS import FileFinder
from SCons.Util import CLVar

Import("env")  # noqa: F821 -- provided by PlatformIO

piolib = env.GetLibBuilders.method.__globals__  # noqa: F821 -- SCons loads this tool outside sys.path
LibBuilderBase = piolib["LibBuilderBase"]
PlatformIOLibBuilder = piolib["PlatformIOLibBuilder"]

prepend_unique = Base.PrependUnique
get_include_dirs = PlatformIOLibBuilder.get_include_dirs
filedir_lookup = FileFinder.filedir_lookup
realpath = functools.cache(os.path.realpath)
include_dirs = {}
directories = {}
LISTS = (list, CLVar)


def prepend_missing(self, delete_existing=False, **kw):
    # PlatformIO walks the whole dependency tree of a library each time another one depends on it. Most of these visits
    # add only values that are already there, but SCons copies all the lists before it finds out.
    if delete_existing or not all(is_present(self._dict.get(key), key, value) for key, value in kw.items()):
        prepend_unique(self, delete_existing, **kw)


def is_present(current, key, value):
    if key == "CPPDEFINES" or type(value) not in LISTS or type(current) is not type(value):
        return False
    try:
        return value == current or set(value) <= set(current)
    except TypeError:  # an item of LIBS that has no hash
        return False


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


Base.PrependUnique = prepend_missing
LibBuilderBase.is_common_builder = is_common_builder
PlatformIOLibBuilder.get_include_dirs = cached_include_dirs
FileFinder.filedir_lookup = cached_filedir_lookup
