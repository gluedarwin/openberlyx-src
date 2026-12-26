"""Geometry and rendering without desktop dependencies."""

import json, re, io, base64, math
from html import escape


def strokes(values):
    for y in range(12):
        for x in range(24):
            if values.get(f"p{x}.{y}") == "1":
                left, top = round(x * 640 / 24), round(y * 400 / 12)
                for delta in (4, 12, 20, 28):
                    yield "#296add", 8, [left, top + delta, left + 26, top + delta]
    items = json.loads(values.get("strokes", "[]"))
    if not isinstance(items, list):
        raise ValueError("Invalid drawing")
    for color, width, xy in items:
        if (
            not re.fullmatch("#[0-9a-fA-F]{6}", color)
            or not isinstance(width, int)
            or not 1 <= width <= 64
        ):
            raise ValueError("Invalid brush")
        if (
            len(xy) < 4
            or len(xy) % 2
            or any(type(n) != int or abs(n) > 10000 for n in xy)
        ):
            raise ValueError("Invalid stroke")
        yield color, width, xy


def background(values):
    from PIL import Image

    if not values.get("bitmap"):
        return Image.new("RGB", (640, 400), "white")
    with Image.open(io.BytesIO(base64.b64decode(values["bitmap"]))) as im:
        if im.size != (640, 400):
            raise ValueError("Unexpected bitmap size")
        return im.convert("RGB")


def raster(values):
    from PIL import ImageDraw

    im = background(values)
    draw = ImageDraw.Draw(im)
    for color, width, xy in strokes(values):
        draw.line(xy, fill=color, width=width, joint="curve")
    return im


def svg(values):
    parts = ['<svg xmlns="http://www.w3.org/2000/svg" width="640" height="400">']
    if values.get("bitmap"):
        parts.append(
            '<image width="640" height="400" href="data:image/png;base64,'
            + base64.b64encode(base64.b64decode(values["bitmap"])).decode()
            + '"/>'
        )
    else:
        parts.append('<rect width="640" height="400" fill="white"/>')
    for color, width, xy in strokes(values):
        points = " ".join(map(str, xy))
        parts.append(
            f'<polyline fill="none" stroke="{color}" stroke-width="{width}" points="{points}"/>'
        )
    return ("".join(parts) + "</svg>").encode()


def slides(values):
    return values.get("text", "").split("\n---\n")


def page(values, ext):
    title = escape(values.get("description", "") or "Page")
    body = values.get("text", "")
    if ext == "md":
        return ("# " + title + "\n\n" + body).encode()
    content = "".join("<p>" + escape(s) + "</p>" for s in body.splitlines())
    return (
        f'<!DOCTYPE html><html xmlns="http://www.w3.org/1999/xhtml"><head><title>{title}</title>'
        '<meta charset="utf-8"/><style>body{max-width:64ch;margin:4rem auto;padding:1rem;'
        "font:18px/1.6 sans-serif;color:#173342}h1{font-size:2.5em}</style></head>"
        f"<body><h1>{title}</h1>{content}</body></html>"
    ).encode()
