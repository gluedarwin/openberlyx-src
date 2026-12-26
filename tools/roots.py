"""Encode the build host's enabled Mozilla CA set, excluding local additions."""
from pathlib import Path
import ssl, struct, sys
store=ssl.create_default_context(cafile="/etc/ssl/certs/ca-certificates.crt")
enabled=set(store.get_ca_certs(binary_form=True))
with open(sys.argv[1],'wb') as out:
    for p in sorted(Path('/usr/share/ca-certificates/mozilla').glob('*.crt')):
        root=ssl.PEM_cert_to_DER_cert(p.read_text())
        if root in enabled:
            out.write(struct.pack('<H',len(root))+root)
    if not out.tell():
        raise RuntimeError("Install ca-certificates")
    out.write(b'\0\0')
