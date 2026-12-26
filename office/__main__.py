import argparse
from .core import APPS
from .shell import Shell

parser = argparse.ArgumentParser()
parser.add_argument("app", choices=list(APPS), nargs="?", default="Kesh")
Shell(parser.parse_args().app).mainloop()
