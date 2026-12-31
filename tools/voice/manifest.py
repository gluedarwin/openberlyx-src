"""Generate only whitelisted data spans from the pinned package (no executable code)."""
import hashlib,sys,struct,zipfile
data=open(sys.argv[1],"rb").read()
digest=hashlib.sha256(data).digest()
if digest.hex()!="a3541ad8b6ce00230bd96fe520d48c3a252e031531bc8337dfccf7553cbca998":
    raise ValueError("wrong release")
print("static const unsigned char pack_digest[32] = {"+",".join(map(str,digest))+"};")
print("static const struct {const char *name; unsigned offset, size, expanded;} files_en[] = {")
with zipfile.ZipFile(sys.argv[1]) as z:
    for path in ("en-us.lm.bin","cmudict-en-us.dict","en-us/mdef","en-us/feat.params","en-us/noisedict","en-us/means","en-us/variances","en-us/transition_matrices","en-us/sendump"):
        f=z.getinfo("pocketsphinx/model/en-us/"+path)
        off=f.header_offset + 30 + sum(struct.unpack_from("<HH",data,f.header_offset+26))
        assert f.compress_type == 8
        print('    {"/voice/%s",%d,%d,%d},'%(path,off,f.compress_size,f.file_size))
print("};")
