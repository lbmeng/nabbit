"""Exercise the release manifest using RecompLauncher's named input conventions."""

from configparser import ConfigParser
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from nabbit_tools.identity import release_profile

ROOT = Path(__file__).resolve().parents[1]


def check_desktop_entry(path, app_id):
    assert path.name == app_id + ".desktop"
    config = ConfigParser(interpolation=None)
    config.optionxform = str
    config.read_string(path.read_text(encoding="utf-8"))
    entry = config["Desktop Entry"]
    assert entry["Icon"] == entry["StartupWMClass"] == app_id


def profile():
    document = release_profile(ROOT)
    assert document["format"] == 1
    assert document["start"]["program"] == document["prepare"]["program"]
    assert document["start"]["opens"] == "game"
    assert document["prepare"]["done"] == ["{data}/installation/current-build.json"]
    fields = {row["id"]: row for row in document["inputs"]}
    assert len(fields) == len(document["inputs"]) == 4
    assert fields["game"]["check"]["ids"] == ["0100EA80032EA000"]
    assert fields["game"]["role"] == "game" and not fields["game"].get("optional")
    assert fields["keys"]["role"] == "key" and not fields["keys"].get("shared")
    assert fields["update"]["role"] == "update" and fields["update"]["optional"]
    assert fields["firmware"]["role"] == "other" and fields["firmware"]["optional"]
    formats = {fmt["type"]: fmt for fmt in fields["game"]["formats"]}
    assert set(formats["file"]["extensions"]) == {"nsp", "xci"}
    assert set(formats["file"]["requires"]) == {"keys", "update"}
    assert not formats["folder"].get("requires")
    assert all(fmt["requires"] == ["keys"] for fmt in fields["firmware"]["formats"])
    # Under Wine the frontend translates inputs and RECOMPLAUNCHER_DATA,
    # but {data} in program arguments would still name a Unix path.
    assert document["start"]["args"] == ["--play"]
    assert document["prepare"]["args"] == [
        "--prepare-game",
        "--game={input:game}",
        "--keys={input:keys}",
        "--update={input:update}",
        "--firmware={input:firmware}",
    ]
    return document


def arguments(document, action, **inputs):
    result = []
    for arg in document[action]["args"]:
        for key, path in inputs.items():
            arg = arg.replace("{input:" + key + "}", str(path))
        if "{input:" not in arg:
            result.append(arg)
    return result
