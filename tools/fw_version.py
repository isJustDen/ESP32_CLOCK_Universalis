# fw_version.py — вписать версию прошивки в сборку (PlatformIO extra_script).
#
# Что делает: берёт `git describe --tags --always --dirty` (например
#   v2.1 или v2.1-3-gabc1234) и пишет include/aegis_version.h с
#   #define AEGIS_VERSION "...".
# Почему так: часы сравнивают свою версию с version.txt релиза на GitHub
#   (services/ota_github). Файл переписывается только при смене версии и
#   подключён в нескольких файлах — пересобираются только они, а не весь
#   проект (как было бы с флагом -D).
#   Файл в .gitignore: он свой у каждой сборки.
# Как проверить: после сборки в логе часов «... версия v...», экран
#   «Настройки → Обновление».
import subprocess
from pathlib import Path

Import("env")  # noqa: F821  (PlatformIO подставляет env)


def git_version() -> str:
    try:
        out = subprocess.run(["git", "describe", "--tags", "--always", "--dirty"],
                             capture_output=True, text=True, timeout=10, check=True,
                             cwd=env["PROJECT_DIR"])  # noqa: F821
        return out.stdout.strip() or "dev"
    except Exception:
        return "dev"


version = git_version()
header = Path(env["PROJECT_DIR"]) / "include" / "aegis_version.h"  # noqa: F821
text = f'// Создан tools/fw_version.py при сборке, не править.\n#pragma once\n#define AEGIS_VERSION "{version}"\n'
if not header.exists() or header.read_text(encoding="utf-8") != text:
    header.write_text(text, encoding="utf-8")
print(f"AegisDesk: версия прошивки {version}")
