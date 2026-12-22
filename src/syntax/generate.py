"""Generate the language service vocabulary from the parser definitions."""
from pathlib import Path
import json
import re
import sys

ROOT = Path(__file__).resolve().parents[2]


def generate():
    words = re.findall(r"WORD\((\w+), (\w+)\)", (ROOT / "src/syntax/words.def").read_text())
    groups = {kind: [name for key, name in words if key == kind]
              for kind in ("KEYWORD", "REMOVED", "TYPE")}
    if len({name for _, name in words}) != len(words):
        raise ValueError("Duplicate language name")
    codes = (ROOT / "src/features/error-handling/codes.def").read_text()
    public = re.findall(r"PUBLIC_CODE\((\w+), (\d+)\)", codes)
    if [int(n) for _, n in public] != list(range(len(public))) or len(dict(public)) != len(public):
        raise ValueError("Invalid public error code sequence")
    groups["errorCodes"] = [name for name, _ in public]
    ids = set()
    for source in (ROOT / 'src').rglob('*'):
        if source.suffix not in {'.inc', '.c', '.h'}:
            continue
        text = source.read_text(encoding='utf-8')
        ids.update(re.findall(r"\[([DW]\d+-[A-Z0-9-]+)\]", text))
        for version, key in re.findall(r'Q(\d+)\(\s*"([A-Z0-9-]+)"', text):
            ids.add(f'D{version}-{key}')
    write('src/i18n/diagnostics.def', ''.join(f'"[{i}]",\n' for i in sorted(ids)))
    write('vscode/src/words.json', json.dumps(groups, indent=2) + '\n')
    grammar = json.loads((ROOT / 'vscode/syntaxes/qyno.tmLanguage.json').read_text())
    types = '|'.join(groups['TYPE'] + ['auto', 'func', 'Error', 'ErrorCode'])
    grammar['repository']['types']['patterns'][0]['match'] = r'\b(?:' + types + r')\b'
    write('vscode/syntaxes/qyno.tmLanguage.json', json.dumps(grammar, ensure_ascii=False, indent=2) + '\n')


def write(name, text):
    path = ROOT / name
    if '--check' in sys.argv:
        if not path.exists() or path.read_text(encoding='utf-8') != text:
            raise ValueError(f'Stale generated file {name}')
    else:
        path.write_bytes(text.encode('utf-8'))


if __name__ == "__main__":
    generate()
