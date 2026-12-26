from ..textview import textview


def mount(shell, doc, bar, frame, change, protect, hint):
    textview(shell, doc, frame, change)
