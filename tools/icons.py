"""Compose Google Material round symbols and the packaged app icons."""
from io import BytesIO
from pathlib import Path
import subprocess
import sys
from PIL import Image

assets=Path("desktop/assets")
symbols=[
    ("apps","729fff","2a56db"),
    ("folder","4285f4","1a73e8"),
    ("terminal","38404b","202124"),
    ("edit_note","ffbe58","ef7217"),
    ("shopping_bag","31bb85","008962"),
    ("settings","87a4c7","5f789b"),
    ("language","35d2c3","058397"),
    ("assessment","40d899","038065"),
    ("info","5eb6ff","3156dc"),
    ("download","ff966c","ef4168"),
    ("extension","9383ff","4540c5"),
    ("folder","70d6ff","3199e6"),
    ("description","b1cef9","568ee0"),
    ("explore","5597ff","185abc"),
    ("photo_camera","55d1bc","086f93"),
    ("code","4382aa","113f69"),
    ("thermostat","fa805b","d33630"),
    ("straighten","4693fc","154fb6"),
    ("people_alt","c69bf8","7753c8"),
    ("local_offer","2fc884","057766"),
    ("check_circle","5891fa","1957c1"),
    ("palette","ce78e6","8e33b2"),
    ("text_snippet","38c9bc","037870"),
    ("dashboard","9983ff","5136d1"),
    ("volume_up","fb7185","a21caf"),
    ("table_chart","3cc692","117361"),
    ("device_hub","62bbff","2554bb"),
    ("grid_view","efa343","ce4b25"),
    ("insert_drive_file","ae80ef","5332ab"),
]
symbols.append(("bixie","",""))
data=bytearray()
art = {1: "files", 3: "theropoda", 6: "network", 13: "browser", 29: "bixie"}
for index,(name,top,bottom) in enumerate(symbols):
    if index in art:
        source = assets/"apps"/(art[index]+".svg")
        png = subprocess.check_output(["rsvg-convert","-w","320" if index==29 else "80","-h","320" if index==29 else "80",str(source)])
        tile = Image.open(BytesIO(png)).convert("RGBA").resize((80,80),Image.Resampling.LANCZOS)
        data.extend(tile.tobytes("raw","BGRA"))
        continue
    if name.endswith(".png"):
        tile=Image.open(assets/name).convert("RGBA").resize((80,80),Image.Resampling.LANCZOS)
    else:
        src=(assets/"material"/(name+".svg")).read_text()
        shape=src[src.index(">")+1:src.rindex("</svg>")]
        svg=f'''<svg xmlns="http://www.w3.org/2000/svg" width="80" height="80">
        <linearGradient id="t" x1=".2" x2=".8" y2="1">
        <stop stop-color="#{top}"/><stop offset="1" stop-color="#{bottom}"/></linearGradient>
        <circle cx="40" cy="41" r="38" fill="#09274e" fill-opacity=".15"/>
        <circle cx="40" cy="39" r="37.5" fill="url(#t)" stroke="#fff" stroke-opacity=".26"/>
        <g transform="translate(16 15) scale(2)" fill="white">{shape}</g></svg>'''
        # Multi-layer app artwork, sampled at the same size as the symbol atlas.
        custom={
          "folder": '<circle cx="40" cy="40" r="38" fill="#4285f4"/><path fill="#d2e3fc" d="M17 29q0-5 5-5h13l6 6h17q5 0 5 5v17q0 5-5 5H22q-5 0-5-5z"/><rect x="17" y="33" width="46" height="24" rx="4" fill="white"/>',
          "terminal": '<circle cx="40" cy="40" r="38" fill="#222326" stroke="#5f6368" stroke-width="1"/><path d="M23 27l13 13-13 13" fill="none" stroke="#8ab4f8" stroke-width="5.6" stroke-linecap="round" stroke-linejoin="round"/><rect x="39" y="51" width="20" height="5" rx="2.5" fill="#fff"/>',
          "settings": '<circle cx="40" cy="40" r="38" fill="#dde3ea"/><g transform="translate(9 9) scale(2.58)" fill="#5f7185">'+shape+'</g><circle cx="40" cy="40" r="10" fill="#f3f6fc"/>',
          "edit_note": '<circle cx="40" cy="40" r="38" fill="#fbbc04"/><rect x="21" y="19" width="38" height="42" rx="5" fill="#fff"/><path stroke="#f9ab00" stroke-width="4" d="M27 29h26M27 39h26M27 49h17"/>',
          "shopping_bag": '<circle cx="40" cy="40" r="38" fill="#fff"/><path fill="#34a853" d="M18 28h44v28q0 5-5 5H23q-5 0-5-5z"/><path stroke="#188038" fill="none" stroke-width="4" d="M30 30v-4a10 10 0 0 1 20 0v4"/><path fill="#fbbc04" d="M18 28h44v8H18z"/><path fill="#4285f4" d="M18 28h14v8H18z"/><path fill="#ea4335" d="M48 28h14v8H48z"/><path stroke="white" fill="none" stroke-width="3" d="M32 43l8 5 8-5M40 48v8M32 43l8-5 8 5v9l-8 5-8-5z"/>',
          "explore": '<circle cx="40" cy="40" r="38" fill="#a8c7fa"/><path d="M7.1 21A38 38 0 0 1 72.9 21H40a19 19 0 0 0-16.45 28.5z" fill="#1967d2"/><path d="M7.1 21l16.45 28.5A19 19 0 0 0 56.45 49.5L40 78A38 38 0 0 1 7.1 21" fill="#669df6"/><circle cx="40" cy="40" r="18" fill="#174ea6" stroke="#fff" stroke-width="4"/>',
        }
        if name in custom:
            svg='<svg xmlns="http://www.w3.org/2000/svg" width="80" height="80">'+custom[name]+'</svg>'
        png=subprocess.run(["rsvg-convert"],input=svg.encode(),stdout=subprocess.PIPE,check=True)
        tile=Image.open(BytesIO(png.stdout)).convert('RGBA')
    data.extend(tile.tobytes("raw","BGRA"))

# Draw these single-color Material symbols with the current desktop ink.
import re
for name in re.findall(r'GLYPH\(\w+, (\w+)\)',Path('desktop/symbols.def').read_text()):
    src=(assets/"material"/(name+".svg")).read_bytes()
    png=subprocess.run(["rsvg-convert","-w","48","-h","48"],input=src,stdout=subprocess.PIPE,check=True)
    data.extend(Image.open(BytesIO(png.stdout)).convert("RGBA").getchannel('A').tobytes())
Path(sys.argv[1]).write_bytes(data)
