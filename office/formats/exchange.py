"""Explicit, narrow format conversions. All exporters return bytes."""

import io, base64, json, zipfile
from pathlib import Path
from html import escape
from .. import render

OUTPUT = {
    "Kesh": "svg png jpg jpeg",
    "Chin": "xlsx",
    "Nevis": "txt md docx pdf",
    "Neshoon": "pptx pdf png.zip svg.zip jpg.zip mp4",
    "Vizi": "md html xhtml php",
    "Khoon": "wav mp3 mp4",
}
INPUT = {
    "Kesh": "png jpg jpeg svg",
    "Nevis": "txt md docx pdf",
    "Chin": "xlsx",
    "Neshoon": "pptx pdf",
    "Vizi": "md html xhtml php",
    "Khoon": "wav mp3 mp4",
}


def bitmap(data):
    from PIL import Image, ImageOps

    with Image.open(io.BytesIO(data)) as src:
        im = ImageOps.contain(src.convert("RGBA"), (640, 400))
        bg = Image.new("RGB", (640, 400), "white")
        bg.paste(im, ((640 - im.width) // 2, (400 - im.height) // 2), im)
        buf = io.BytesIO()
        bg.save(buf, "PNG")
        return base64.b64encode(buf.getvalue()).decode()


def read(path, app):
    path = Path(path)
    kind = path.suffix[1:].lower()
    if kind not in INPUT[app].split():
        raise ValueError("Unsupported input")
    if app == "Kesh":
        data = path.read_bytes()
        if kind != "svg":
            return {"bitmap": bitmap(data)}
        import xml.etree.ElementTree as ET

        root = ET.fromstring(data)
        if (
            root.tag != "{http://www.w3.org/2000/svg}svg"
            or root.get("width") != "640"
            or root.get("height") != "400"
        ):
            raise ValueError("Only 640 × 400 Kesh SVG supported")
        out = {}
        lines = []
        for child in root:
            tag = child.tag.split("}")[-1]
            if tag == "polyline" and child.get("fill") == "none":
                lines.append(
                    [
                        child.attrib["stroke"],
                        int(child.attrib["stroke-width"]),
                        list(map(int, child.attrib["points"].split())),
                    ]
                )
            elif tag == "image" and child.get("href", "").startswith(
                "data:image/png;base64,"
            ):
                out["bitmap"] = bitmap(
                    base64.b64decode(child.attrib["href"].split(",", 1)[1])
                )
            elif tag != "rect" or child.get("fill") != "white":
                raise ValueError("Unsupported SVG object")
        out["strokes"] = json.dumps(lines)
        list(render.strokes(out))
        return out
    if app == "Chin":
        import openpyxl

        wb = openpyxl.load_workbook(path, read_only=True)
        try:
            ws = wb.active
            if (
                len(wb.sheetnames) != 1
                or (ws.max_column or 0) > 8
                or (ws.max_row or 0) > 12
            ):
                raise ValueError("Only one A1:H12 worksheet is supported")
            return {
                c.coordinate: str(c.value)
                for row in ws
                for c in row
                if c.value is not None
            }
        finally:
            wb.close()
    if kind == "docx":
        from docx import Document

        return {"text": "\n".join(p.text for p in Document(path).paragraphs)}
    if kind == "pptx":
        from pptx import Presentation

        return {
            "text": "\n---\n".join(
                "\n".join(s.text for s in slide.shapes if s.has_text_frame)
                for slide in Presentation(path).slides
            )
        }
    if kind == "pdf":
        import fitz

        with fitz.open(path) as pdf:
            sep = "\n---\n" if app == "Neshoon" else "\n"
            return {"text": sep.join(page.get_text() for page in pdf)}
    if app == "Khoon":
        from .sound import import_audio

        return import_audio(path)
    return {"text": path.read_text(encoding="utf-8")}


def export(doc, kind):
    app, v = doc.app, doc.values
    if kind not in OUTPUT[app].split():
        raise ValueError("Unsupported export")
    buf = io.BytesIO()
    text = v.get("text", "")
    if app == "Vizi":
        return render.page(v, kind)
    if app == "Khoon":
        from .sound import audio

        return audio(v, kind)
    if app == "Kesh":
        if kind == "svg":
            return render.svg(v)
        render.raster(v).save(buf, "PNG" if kind == "png" else "JPEG")
    elif kind in ("txt", "md"):
        return text.encode()
    elif kind == "docx":
        from docx import Document

        docx = Document()
        for line in text.split("\n"):
            docx.add_paragraph(line)
        docx.save(buf)
    elif kind == "xlsx":
        import openpyxl

        wb = openpyxl.Workbook()
        for k in cells():
            if v.get(k):
                cell = wb.active[k]
                cell.value = v[k]
                cell.data_type = "s"
        wb.save(buf)
    elif kind == "pptx":
        from pptx import Presentation
        from pptx.util import Inches

        deck = Presentation()
        for slide in render.slides(v):
            frame = (
                deck.slides.add_slide(deck.slide_layouts[6])
                .shapes.add_textbox(Inches(1), Inches(1), Inches(8), Inches(5))
                .text_frame
            )
            frame.word_wrap = True
            frame.text = slide
        deck.save(buf)
    elif kind == "pdf":
        from reportlab.pdfgen.canvas import Canvas
        import textwrap

        pdf = Canvas(buf, pagesize=(960, 540) if app == "Neshoon" else (595, 842))
        for page in render.slides(v) if app == "Neshoon" else [text]:
            y = 480 if app == "Neshoon" else 782
            for line in page.split("\n"):
                for part in textwrap.wrap(line, 76) or [""]:
                    if y < 48:
                        if app == "Neshoon":
                            raise ValueError("Slide text overflows page")
                        pdf.showPage()
                        y = 782
                    if not part.isascii():
                        raise ValueError("PDF currently requires ASCII text")
                    pdf.drawString(48, y, part)
                    y -= 19
            pdf.showPage()
        pdf.save()
    elif kind == "mp4":
        from .sound import movie

        return movie(render.slides(v))
    elif kind.endswith(".zip"):
        ext = kind.split(".")[0]
        with zipfile.ZipFile(buf, "w", zipfile.ZIP_DEFLATED) as z:
            for i, slide in enumerate(render.slides(v), 1):
                z.writestr(f"{i:03}.{ext}", slide_image(slide, ext))
    return buf.getvalue()


def slide_image(slide, ext):
    import textwrap

    lines = [
        part for line in slide.split("\n") for part in (textwrap.wrap(line, 48) or [""])
    ]
    if len(lines) > 12:
        raise ValueError("Slide exceeds 12 wrapped lines")
    if ext == "svg":
        text = "".join(
            f'<text x="50" y="{75+i*36}" font-size="26">{escape(s)}</text>'
            for i, s in enumerate(lines)
        )
        return (
            '<svg xmlns="http://www.w3.org/2000/svg" width="960" height="540">'
            '<rect width="960" height="540" fill="#ffffff"/>' + text + "</svg>"
        ).encode()
    if not slide.isascii():
        raise ValueError("Raster slides currently require ASCII")
    from PIL import Image, ImageDraw

    im = Image.new("RGB", (960, 540), "white")
    draw = ImageDraw.Draw(im)
    for i, line in enumerate(lines):
        draw.text((50, 50 + i * 36), line, fill="black", font_size=25)
    buf = io.BytesIO()
    im.save(buf, "PNG" if ext == "png" else "JPEG")
    return buf.getvalue()


def cells():
    return [f"{c}{r}" for r in range(1, 13) for c in "ABCDEFGH"]
