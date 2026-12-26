from ..textview import textview


def mount(shell, doc, bar, frame, change, protect, hint):
    from ..render import slides

    hint("Separate slides with --- on its own line")

    def pages(values):
        return [(f"Slide {i}", s) for i, s in enumerate(slides(values), 1)]

    textview(shell, doc, frame, change, pages)
