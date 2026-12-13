# =============================================================================
#  srmodels.py — прошить модель слова-активатора в раздел «model»
# =============================================================================
#  Что делает:
#    Добавляет в PlatformIO команду:
#        pio run -e aegisdesk -t srmodels
#    (в VS Code: PlatformIO -> aegisdesk -> Custom -> srmodels).
#    Она записывает файл srmodels.bin из ядра Arduino (модели ESP-SR:
#    слово-активатор «Hi ESP», распознавание тишины) по адресу раздела model.
#
#  Почему так:
#    - Модель весит 3,2 МБ. Писать её при каждой прошивке — лишние 40 секунд,
#      а меняется она только вместе с ядром. Поэтому отдельная команда,
#      один раз.
#    - Адрес берётся из partitions.csv, а не пишется руками: поменяешь
#      таблицу разделов — команда сама запишет модель куда надо.
#
#  С чем связан:
#    partitions.csv (раздел model), src/services/wake_word.cpp (читает модель).
#
#  Как проверить:
#    После прошивки модели в логе платы: «Слово-активатор: модель найдена».
# =============================================================================

import csv
import subprocess
from pathlib import Path

Import("env")  # noqa: F821 — объект PlatformIO

platform = env.PioPlatform()  # noqa: F821


def model_offset():
    """Адрес раздела model из partitions.csv."""
    table = Path(env.subst("$PROJECT_DIR")) / env.GetProjectOption("board_build.partitions")  # noqa: F821
    with open(table, encoding="ascii") as f:
        for row in csv.reader(line for line in f if not line.lstrip().startswith("#")):
            if row and row[0].strip() == "model":
                return row[3].strip(), int(row[4].strip(), 16)
    raise RuntimeError("в partitions.csv нет раздела model")


def flash_srmodels(target, source, env):
    libs = Path(platform.get_package_dir("framework-arduinoespressif32-libs"))
    model_bin = libs / "esp32s3" / "esp_sr" / "srmodels.bin"
    if not model_bin.exists():
        print(f"Нет файла {model_bin}")
        return 1
    offset, size = model_offset()
    if model_bin.stat().st_size > size:
        print(f"Модель {model_bin.stat().st_size} байт не влезает в раздел model ({size} байт)")
        return 1
    if not env.subst("$UPLOAD_PORT"):
        env.AutodetectUploadPort()
    cmd = [
        env.subst("$UPLOADER").strip('"'),
        "--chip", "esp32s3",
        "--port", env.subst("$UPLOAD_PORT"),
        "--baud", env.subst("$UPLOAD_SPEED"),
        "write-flash", offset, str(model_bin),
    ]
    print(f"Пишу модель слова-активатора по адресу {offset}...")
    return subprocess.run(cmd, check=False).returncode


env.AddCustomTarget(  # noqa: F821
    name="srmodels",
    dependencies=None,
    actions=[flash_srmodels],
    title="Прошить модель слова-активатора",
    description="Записать srmodels.bin (ESP-SR) в раздел model, нужно один раз",
)
