"""PlatformIO post-build script to create a single merged ESP32-S3 binary for
ESP Web Tools (Web Serial) and direct 0x0 flashing.
"""

import os
import subprocess

Import("env")  # noqa: F821


def merge_bin(source, target, env):
    board_config = env.BoardConfig()
    mcu = board_config.get("build.mcu", "esp32s3")
    flash_size = board_config.get("upload.flash_size", "8MB")
    flash_freq = board_config.get("build.f_flash", "80000000L")
    freq_str = "80m" if "80" in str(flash_freq) else "40m"

    # ESP Web Tools cannot patch QIO headers on the fly; DIO boots reliably everywhere.
    flash_mode = "dio"

    app_bin = str(target[0])
    build_dir = os.path.dirname(app_bin)
    merged_bin = os.path.join(build_dir, "firmware-merged.bin")

    app_offset = env.subst("$ESP32_APP_OFFSET") or "0x10000"

    platform = env.PioPlatform()
    esptool_dir = platform.get_package_dir("tool-esptoolpy")
    esptool_py = os.path.join(esptool_dir, "esptool.py")

    cmd = [
        env.subst("$PYTHONEXE"),
        esptool_py,
        "--chip",
        mcu,
        "merge_bin",
        "-o",
        merged_bin,
        "--flash_mode",
        flash_mode,
        "--flash_freq",
        freq_str,
        "--flash_size",
        flash_size,
    ]

    for offset, img_path in env.get("FLASH_EXTRA_IMAGES", []):
        cmd.extend([str(offset), env.subst(str(img_path))])

    cmd.extend([app_offset, app_bin])

    print(f"[merge_bin] Generating {merged_bin} ({mcu}, {flash_size}, {flash_mode}, {freq_str})")
    subprocess.run(cmd, check=True)
    size_kb = os.path.getsize(merged_bin) / 1024.0
    print(f"[merge_bin] Created {merged_bin} ({size_kb:.1f} KB)")


env.AddPostAction("$BUILD_DIR/${PROGNAME}.bin", merge_bin)  # noqa: F821
