"""Firefox's tokenizer normally supplies the first two characters of each name."""
from pathlib import Path
import re
entries = Path('vendor/firefox/nsHtml5NamedCharactersInclude.inc').read_text()
pairs = re.findall(r'NAMED_CHARACTER_REFERENCE\(\s*(\d+),\s*/\*\s*(.)\s+(.)\s*\*/', entries)
assert len(pairs)==2231
for i,(index,a,b) in enumerate(pairs):
    assert i==int(index) and a.isalpha() and b.isalpha()
    print("{'%s','%s'},"%(a,b))
