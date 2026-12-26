import argparse
from .core import APPS


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("app", choices=list(APPS), nargs="?")
    name = parser.parse_args().app
    if name:
        from .sessions import start

        start(name)
    else:
        from .manager import Manager

        Manager().mainloop()


if __name__ == "__main__":
    main()
