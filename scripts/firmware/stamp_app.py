"""stamp_app.py: stamps the application image for the CAN bootloader.

After the build, runs PunderCAN's scripts/stamp_image.py on firmware.bin:
it writes the image size and CRC-32 into the app descriptor's reserved
words, which the bootloader checks on every boot (PunderCAN docs/design.md,
"The image CRC"). An unstamped image never runs, so this is not optional.

PlatformIO post-build script:
    extra_scripts = post:scripts/firmware/stamp_app.py
"""

import os

Import("env")  # noqa: F821 -- SCons Import

stamp = os.path.join(env.subst("$PROJECT_LIBDEPS_DIR"), env.subst("$PIOENV"),  # noqa: F821
                     "PunderCAN", "scripts", "stamp_image.py")
env.AddPostAction(  # noqa: F821
    "$BUILD_DIR/${PROGNAME}.bin",
    env.VerboseAction(f'"$PYTHONEXE" "{stamp}" "$BUILD_DIR/${{PROGNAME}}.bin"',  # noqa: F821
                      "Stamping $BUILD_DIR/${PROGNAME}.bin for the CAN bootloader"),
)
