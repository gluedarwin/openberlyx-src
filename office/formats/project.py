"""BO1. ASCII header, then one pair of hex-encoded UTF-8 strings per line."""

import re


def encode(ext, fields):
    rows = ["BO1 " + ext]
    for key, val in sorted(fields.items()):
        if not key:
            raise ValueError("Empty field name")
        rows.append(key.encode().hex() + " " + val.encode().hex())
    return ("\n".join(rows) + "\n").encode("ascii")


def decode(ext, raw):
    head, sep, body = raw.partition(b"\n")
    if not sep or not raw.endswith(b"\n") or head != ("BO1 " + ext).encode():
        raise ValueError("Invalid or incompatible project header")
    result = {}
    for line in body.split(b"\n")[:-1]:
        if not re.fullmatch(rb"[a-f0-9]+ [a-f0-9]*", line):
            raise ValueError("Invalid project record")
        key, value = (bytes.fromhex(x.decode()).decode() for x in line.split(b" "))
        if key in result:
            raise ValueError("Duplicate project field")
        result[key] = value
    return result
