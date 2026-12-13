# PlatformIO builder for the PY32F071 port.
#
# The PY32F071 image is a CMake project (platform/py32f071/CMakeLists.txt).
# This builder runs that project, so that `pio run -e micropetal` builds the
# image. It is the only supported build: CMake holds the sources, the chip and
# the toolchain, and platformio.ini holds the firmware defines. CMake refuses
# to configure without them. The builder adds no compiler flags of its own.
#
# Env options (platformio.ini):
#   custom_rurp_board  RURP_BOARD for CMake. Default: micropetal.
#   custom_usb_vid, custom_usb_pid, custom_usb_manufacturer, custom_usb_product
#                      The USB identity (RURP_USB_VID, RURP_USB_PID,
#                      RURP_USB_MANUFACTURER, RURP_USB_PRODUCT). CMake has
#                      no defaults: it refuses to configure without them.
#   custom_cmake_args  More -D options for CMake, for the options that select
#                      sources, for example -DRURP_MICROPETAL_VPP_DAC=ON.
#   build_flags        The firmware defines, as for the AVR envs. Each -D goes
#                      to CMake in RURP_FW_DEFINES, and a -D without a value
#                      becomes NAME=1. Two defines map to CMake options
#                      instead: -D DEV_TOOLS=1 sets RURP_DEV_TOOLS=ON (it adds
#                      src/dev_tools.cpp), and VERSION sets RURP_BUILD_VERSION.
#                      PLATFORMIO_BUILD_FLAGS adds to them, as for AVR.
#
# The CMake build directory is the env's build directory, so the image is
# .pio/build/<env>/firestarter_<board>.hex, as for the AVR envs. All envs share
# one SDK clone in .pio/py32f071_deps. PlatformIO empties .pio/build when
# platformio.ini changes; the SDK clone is outside it and stays.
#
# Paths come from the include and workspace dirs, not from $PROJECT_DIR. The
# meta repository's generated /workspaces/platformio.ini keeps $PROJECT_DIR at
# the repo root and moves those dirs into firestarter_fw/, so both layouts
# build the same image.

import os
import shlex
import shutil
import subprocess

from SCons.Script import AlwaysBuild, Default, DefaultEnvironment

env = DefaultEnvironment()

FW_DIR = os.path.dirname(env.subst("$PROJECT_INCLUDE_DIR"))
BUILD_DIR = env.subst("$BUILD_DIR")
SOURCE_DIR = os.path.join(FW_DIR, "platform", "py32f071")
DEPS_DIR = os.path.join(env.subst("$PROJECT_WORKSPACE_DIR"), "py32f071_deps")
REQUIRED_TOOLS = ("cmake", "ninja", "arm-none-eabi-gcc", "arm-none-eabi-objcopy")

# Defines that CMake sets from the board, the chip or a source-selecting
# option. build_flags must not set them.
CMAKE_OWNED_DEFINES = (
    "USE_HAL_DRIVER",
    "PY32F071xB",
    "RURP_PLATFORM_PY32F071",
    "RURP_BOARD_NAME",
    "RURP_PY32_PINMAP_HEADER",
    "RURP_PY32F071_PINMAP_CONFIGURED",
    "RURP_HAS_VPP_DAC",
    # From the custom_usb_* options.
    "FIRESTARTER_USB_VID",
    "FIRESTARTER_USB_PID",
)
# Defines that map to a CMake option, not to RURP_FW_DEFINES.
CMAKE_OPTION_DEFINES = ("DEV_TOOLS", "VERSION")


class BuildFlagError(Exception):
    pass


def _defines():
    """Return the -D defines of this env as a dict (name -> value or None)."""
    defines = {}
    flags = env.ParseFlags(env.get("BUILD_FLAGS", []))
    items = list(flags.get("CPPDEFINES", [])) + list(env.get("CPPDEFINES", []))
    for item in items:
        if isinstance(item, (list, tuple)) and len(item) == 2:
            defines[str(item[0])] = str(item[1])
        else:
            defines[str(item)] = None
    return defines


def _unquote(value):
    """VERSION comes from version_from_git.py as \\"3.3.2b4\\"; strip the quotes."""
    v = value.strip()
    for quote in ('\\"', '"'):
        if v.startswith(quote) and v.endswith(quote) and len(v) >= 2 * len(quote):
            return v[len(quote):-len(quote)]
    return v


def _fw_defines(defines):
    """Return the firmware defines for RURP_FW_DEFINES, as NAME=VALUE."""
    owned = sorted(set(defines) & set(CMAKE_OWNED_DEFINES))
    if owned:
        raise BuildFlagError(
            "build_flags must not set %s: CMake sets it for the board."
            % ", ".join(owned)
        )
    result = []
    for name in sorted(defines):
        if name in CMAKE_OPTION_DEFINES:
            continue
        value = "1" if defines[name] is None else defines[name]
        if ";" in name or ";" in value:
            raise BuildFlagError("build_flags define %s=%s contains ';'." % (name, value))
        result.append("%s=%s" % (name, value))
    return result


def _cmake_configure_args():
    defines = _defines()
    fw_defines = _fw_defines(defines)
    board = env.GetProjectOption("custom_rurp_board", "micropetal")
    dev_tools = "DEV_TOOLS" in defines and defines["DEV_TOOLS"] != "0"
    args = [
        "cmake",
        "-S", SOURCE_DIR,
        "-B", BUILD_DIR,
        "-G", "Ninja",
        "-DCMAKE_BUILD_TYPE=Release",
        "-DCMAKE_EXPORT_COMPILE_COMMANDS=ON",
        "-DRURP_BOARD=%s" % board,
        "-DRURP_DEV_TOOLS=%s" % ("ON" if dev_tools else "OFF"),
        "-DFETCHCONTENT_BASE_DIR:PATH=%s" % DEPS_DIR,
        # Always given, also when empty, so that no old cache value stays.
        "-DRURP_FW_DEFINES=%s" % ";".join(fw_defines),
    ]
    # Always given, also when empty, so that no old cache value stays and
    # CMake refuses a missing option.
    for option, cmake_var in (
        ("custom_usb_vid", "RURP_USB_VID"),
        ("custom_usb_pid", "RURP_USB_PID"),
        ("custom_usb_manufacturer", "RURP_USB_MANUFACTURER"),
        ("custom_usb_product", "RURP_USB_PRODUCT"),
    ):
        args.append("-D%s=%s" % (cmake_var, env.GetProjectOption(option, "")))
    # version_from_git.py (a pre: script) gives VERSION from the git tags.
    # Without it (no git, no release tag), include/version.h applies.
    if defines.get("VERSION"):
        args.append("-DRURP_BUILD_VERSION=%s" % _unquote(defines["VERSION"]))
    args += shlex.split(env.GetProjectOption("custom_cmake_args", ""))
    return args


def _run(args):
    print(" ".join(shlex.quote(a) for a in args))
    return subprocess.call(args, cwd=FW_DIR)


def cmake_build(target, source, env):
    missing = [t for t in REQUIRED_TOOLS if shutil.which(t) is None]
    if missing:
        print(
            "Error: the PY32F071 build needs %s on PATH. Install cmake, ninja "
            "and the GNU Arm toolchain with newlib "
            "(Debian/Ubuntu: cmake ninja-build gcc-arm-none-eabi "
            "binutils-arm-none-eabi libnewlib-arm-none-eabi "
            "libstdc++-arm-none-eabi-newlib)." % ", ".join(missing)
        )
        return 1
    try:
        configure = _cmake_configure_args()
    except BuildFlagError as error:
        print("Error: %s" % error)
        return 1
    return _run(configure) or _run(["cmake", "--build", BUILD_DIR])


def refuse_upload(target, source, env):
    print(
        "Error: PlatformIO cannot install a PY32F071 image. The CLI installs "
        "release images: put the board in BOOT0 mode and run "
        "`firestarter fw -i -b micropetal`. A local image needs SWD or a "
        "vendor tool for the PY32F071 ROM loader."
    )
    return 1


build = env.Alias("buildprog", None, env.VerboseAction(cmake_build, "Building with CMake"))
AlwaysBuild(build)
Default(build)

upload = env.Alias("upload", build, env.VerboseAction(refuse_upload, "Upload"))
AlwaysBuild(upload)
