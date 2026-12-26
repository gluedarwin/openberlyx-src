from ..textview import textview


def mount(shell, doc, bar, frame, change, protect, hint):
    hint("Description is the page heading. Each line becomes a paragraph.")

    def pages(values):
        return [(values.get("description") or "Page", values.get("text", ""))]

    textview(shell, doc, frame, change, pages)
