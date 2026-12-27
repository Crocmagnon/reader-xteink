"""PlatformIO pre-script for [env:simulator_x4pro]: adds the HAL calls the pinned crosspoint-simulator lacks.

Upstream firmware gained these with the merges of 2026-12-11, 2026-12-18 and 2026-12-27; crosspoint-simulator (pinned in platformio.ini) has
no stub for them yet. Each patch edits the downloaded library in .pio/libdeps once (it checks its own text first).
An anchor that is not found stops the build: the simulator changed, so drop the patch it now covers, and drop this
script once none is left.
"""

from pathlib import Path

Import("env")  # noqa: F821 (PlatformIO injects it)

SRC = Path(env.subst("$PROJECT_LIBDEPS_DIR"), env.subst("$PIOENV"), "simulator", "src")  # noqa: F821
MARK = "  // reader-xteink dev/sim_compat.py\n"

# (file, anchor, text, before): text goes after the anchor, or before it when `before` is true.
PATCHES = [
    ("BoardConfig.h", "    int8_t toggleSwitch = -1;\n", "    int8_t back = -1;\n    int8_t power = -1;\n", False),
    (
        "BoardConfig.h",
        "inline bool hasTouch() {",
        "constexpr int8_t PIN_UNASSIGNED = -1;\ninline bool hasHorizontalKeys() { return true; }\n",
        True,
    ),
    (
        "HalDisplay.h",
        "  const char* controllerName() const;\n",
        "  void imageGrayLevels(uint8_t levels[4]) const {\n"
        "    levels[0] = 0;\n    levels[1] = 85;\n    levels[2] = 170;\n    levels[3] = 255;\n  }\n"
        "  void refreshVcom() {}\n",
        False,
    ),
    (
        "HalDisplay.h",
        "  void displayWindow(int x, int y, int w, int h);\n",
        "  void displayWindow(uint16_t x, uint16_t y, uint16_t w, uint16_t h, bool) {\n"
        "    displayWindow(int(x), int(y), int(w), int(h));\n  }\n",
        False,
    ),
    (
        "HalGPIO.h",
        "  bool verifyPowerButtonWakeup();\n",
        "  bool verifyPowerButtonWakeup(unsigned long) { return true; }\n  bool consumeTouchEdge() { return false; }\n",
        False,
    ),
    (
        "HalClock.h",
        "  bool localTime(struct tm &out) const;\n",
        "  bool utcNow(time_t& out) const {\n    if (!_available) return false;\n"
        "    out = time(nullptr);\n    return true;\n  }\n",
        False,
    ),
    (
        "HalDisplay.h",
        "class HalDisplay {\n",
        "#define CROSSPOINT_GRAY_UI 0\n#define CROSSPOINT_UI_SCALE 0\n#define CROSSPOINT_HIRES_UI_ICONS 0\n"
        "#define CROSSPOINT_GRAY16_TUNING 0\n",
        True,
    ),
    (
        "HalDisplay.h",
        "  // Display dimensions\n",
        "  static constexpr float UI_SCALE = 1.0f;\n",
        True,
    ),
    (
        "HalDisplay.h",
        "  void cleanupGrayscaleBuffers(const uint8_t *bwBuffer);\n",
        "  void setGlassFrame(const uint8_t*) {}\n"
        "  void displayGrayBuffer(bool turnOffScreen, void (*idleWork)(void*), void* ctx) {\n"
        "    displayGrayBuffer(turnOffScreen);\n    if (idleWork) idleWork(ctx);\n  }\n",
        False,
    ),
]


def apply(name, anchor, text, before):
    path = SRC / name
    source = path.read_text()
    text = MARK + text
    if text in source:
        return
    if source.count(anchor) != 1:
        raise SystemExit(f"sim_compat: {anchor!r} not found once in {path}; update dev/sim_compat.py")
    path.write_text(source.replace(anchor, text + anchor if before else anchor + text))
    print(f"sim_compat: patched {name}")


for patch in PATCHES:
    apply(*patch)
