"""Generate the language service vocabulary from the parser definitions."""
from pathlib import Path
import json
import re

ROOT = Path(__file__).resolve().parents[2]


def generate():
    words = re.findall(r"WORD\((\w+), (\w+)\)", (ROOT / "src/syntax/words.def").read_text())
    groups = {kind: [name for key, name in words if key == kind]
              for kind in ("KEYWORD", "REMOVED", "TYPE")}
    if len({name for _, name in words}) != len(words):
        raise ValueError("Duplicate language name")
    (ROOT / "vscode/src/words.json").write_text(json.dumps(groups, indent=2) + "\n")


if __name__ == "__main__":
    generate()
