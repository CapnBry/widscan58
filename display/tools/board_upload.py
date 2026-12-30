# Uploads the env's board configuration (custom_display_board, a file in
# boards/) with the firmware. A pre: script: the platform builds the upload
# command from FLASH_EXTRA_IMAGES before post: scripts run.
# GPL-3.0-or-later.
import os
import sys

Import("env")  # noqa: F821 (SCons)

sys.path.insert(0, os.path.join(env.subst("$PROJECT_DIR"), "tools"))  # noqa: F821
import board_image  # noqa: E402

build_dir = env.subst("$BUILD_DIR")  # noqa: F821
os.makedirs(build_dir, exist_ok=True)
path = os.path.join(build_dir, "board.bin")
with open(path, "wb") as fp:
    fp.write(board_image.image(env.GetProjectOption("custom_display_board")))  # noqa: F821
env.Append(FLASH_EXTRA_IMAGES=[(hex(board_image.partition_offset()), path)])  # noqa: F821
