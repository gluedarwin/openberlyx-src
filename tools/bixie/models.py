"""Bixie's local model store and inference. No prompt is sent over HTTP."""

import hashlib
import json
import os
import shutil
from pathlib import Path
from urllib.request import Request, urlopen

CATALOG = json.loads(Path(__file__).with_name("catalog.json").read_text())
ROOT = Path(os.getenv("BIXIE_HOME", Path.home() / ".local/share/openberlyx/bixie"))
os.environ.setdefault("OPENBLAS_NUM_THREADS", "2")


def verified(path, sha):
    with path.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest() == sha


def fetch(path, url, size, sha, progress, stop):
    """Resume only a matching range. Never expose a partial model as installed."""
    path.parent.mkdir(mode=0o700, parents=True, exist_ok=True)
    if path.exists() and path.stat().st_size == size and verified(path, sha):
        return
    if os.getenv("OB_OFFLINE"):
        raise ValueError("Downloads disabled in offline mode")
    part = path.with_suffix(path.suffix + ".part")
    offset = part.stat().st_size if part.exists() else 0
    if offset >= size:
        offset = 0
    headers = {"Range": f"bytes={offset}-"} if offset else {}
    with urlopen(Request(url, headers=headers), timeout=45) as src:
        if src.status == 200:
            offset = 0
        elif src.status != 206 or not src.headers.get("Content-Range", "").startswith(
            f"bytes {offset}-"
        ):
            raise ValueError("Wrong server range")
        if shutil.disk_usage(path.parent).free < size - offset + 1024**2:
            raise OSError("Not enough local space")
        with part.open("ab" if offset else "wb") as f:
            while chunk := src.read(256 * 1024):
                if stop.is_set():
                    raise InterruptedError
                offset += len(chunk)
                if offset > size:
                    raise ValueError("Unexpected weight size")
                f.write(chunk)
                progress(offset)
    if offset != size:
        raise OSError("Incomplete download. Retry to resume")
    if not verified(part, sha):
        part.unlink()
        raise ValueError("Checksum mismatch")
    part.replace(path)


def available(model):
    return all(
        (ROOT / f["name"]).is_file() and (ROOT / f["name"]).stat().st_size == f["size"]
        for f in model["files"]
    )


def download(model, notify, stop):
    total = sum(f["size"] for f in model["files"])
    done, last = 0, -1

    def progress(n):
        nonlocal last
        percent = (done + n) * 100 // total
        if percent != last:
            notify(f"Downloading {model['alias']}   {percent}%")
            last = percent

    for f in model["files"]:
        url = f"https://huggingface.co/{model['repo']}/resolve/{model['revision']}/{f['name']}"
        fetch(ROOT / f["name"], url, f["size"], f["sha256"], progress, stop)
        done += f["size"]


class FloatLM:
    """Single-sequence Llama decoder for the exact 16-layer FloatLM 190M checkpoint."""

    def __init__(self):
        import numpy as np
        from tokenizers import Tokenizer

        self.tokenizer = Tokenizer.from_file(str(ROOT / "tokenizer.json"))
        path = ROOT / "model.safetensors"
        with path.open("rb") as f:
            length = int.from_bytes(f.read(8), "little")
            info = json.loads(f.read(length))
        self.w = {}
        for key, t in info.items():
            if key != "__metadata__":
                assert t["dtype"] == "F16"
                self.w[key] = np.memmap(
                    path,
                    mode="r",
                    dtype="<f2",
                    shape=tuple(t["shape"]),
                    offset=8 + length + t["data_offsets"][0],
                ).astype("f")
        angles = np.outer(np.arange(1024), 10000.0 ** (-np.arange(32) / 32)).astype("f")
        self.cos, self.sin = np.cos(angles), np.sin(angles)
        self.cache = np.empty((16, 2, 12, 1024, 64), dtype="f")

    def step(self, ids, start):
        import numpy as np

        end = start + len(ids)

        def norm(x, key):
            return (
                x
                * (1 / np.sqrt((x * x).mean(-1, keepdims=True) + 1e-5))
                * self.w[key + ".weight"]
            )

        def heads(x, rotary=True):
            x = x.reshape(-1, 12, 64).transpose(1, 0, 2)
            if not rotary:
                return x
            a, b = x[:, :, :32], x[:, :, 32:]
            c, s = self.cos[start:end], self.sin[start:end]
            return np.concatenate((a * c - b * s, a * s + b * c), axis=-1)

        x = self.w["model.embed_tokens.weight"][ids]
        for i, (k, v) in enumerate(self.cache):
            p = f"model.layers.{i}."
            h = norm(x, p + "input_layernorm")
            a = p + "self_attn."
            q = heads(h @ self.w[a + "q_proj.weight"].T)
            k[:, start:end] = heads(h @ self.w[a + "k_proj.weight"].T)
            v[:, start:end] = heads(h @ self.w[a + "v_proj.weight"].T, False)
            score = (q @ k[:, :end].transpose(0, 2, 1)) / 8
            if len(ids) > 1:
                score[
                    :, np.arange(end)[None, :] > np.arange(start, end)[:, None]
                ] = -np.inf
            score = np.exp(score - score.max(-1, keepdims=True))
            attn = (score / score.sum(-1, keepdims=True)) @ v[:, :end]
            x += (
                attn.transpose(1, 0, 2).reshape(-1, 768) @ self.w[a + "o_proj.weight"].T
            )
            h = norm(x, p + "post_attention_layernorm")
            a = p + "mlp."
            gate = h @ self.w[a + "gate_proj.weight"].T
            x += (
                gate / (1 + np.exp(-gate)) * (h @ self.w[a + "up_proj.weight"].T)
            ) @ self.w[a + "down_proj.weight"].T
        return self.w["lm_head.weight"] @ norm(x[-1], "model.norm")

    def generate(self, question, history):
        text = "Question: What is the color of grass?\nAnswer: Green.\n"
        for turn in [*history, {"role": "user", "content": question}]:
            text += (
                ("Question: " if turn["role"] == "user" else "Answer: ")
                + turn["content"]
                + "\n"
            )
        ids = self.tokenizer.encode(text + "Answer:").ids[-512:]
        pos, result, sent = 0, [], ""
        for _ in range(96):
            logits = self.step(ids, pos)
            pos += len(ids)
            for t in set(result[-20:]):
                logits[t] -= 1
            token = int(logits.argmax())
            if not token:
                return
            result.append(token)
            decoded = self.tokenizer.decode(result)
            if "\n" in decoded:
                yield decoded[len(sent) :].split("\n")[0]
                return
            if not decoded.endswith("\ufffd"):
                yield decoded[len(sent) :]
                sent = decoded
            ids = [token]


class Engine:
    def __init__(self):
        self.loaded = None
        self.model = None
        self.history = []

    def unload(self):
        self.model = self.loaded = None
        self.history.clear()

    def chat(self, idx, question, stop):
        if self.loaded != idx:
            self.unload()
            files = CATALOG[idx]["files"]
            for f in files:
                if not verified(ROOT / f["name"], f["sha256"]):
                    raise ValueError("Model damaged. Re-download it.")
            if idx == 0:
                self.model = FloatLM()
            else:
                from llama_cpp import Llama

                self.model = Llama(
                    model_path=str(ROOT / files[0]["name"]),
                    n_ctx=2048,
                    chat_format="chatml",
                    n_threads=min(os.cpu_count() or 1, 2),
                    n_threads_batch=min(os.cpu_count() or 1, 2),
                    verbose=False,
                )
            self.loaded = idx
        user = {"role": "user", "content": question}
        if idx == 0:
            parts = self.model.generate(question, self.history)
        else:
            system = {
                "role": "system",
                "content": "You are Bixie, a helpful, concise local assistant. Answer in the user’s language. You cannot execute actions or inspect files.",
            }
            while (
                self.history
                and sum(len(t["content"].encode()) for t in self.history) > 1050
            ):
                del self.history[:2]
            stream = self.model.create_chat_completion(
                messages=[system, *self.history, user],
                max_tokens=280,
                temperature=0.35,
                stream=True,
            )
            parts = (p["choices"][0]["delta"].get("content", "") for p in stream)
        answer = ""
        for part in parts:
            if stop.is_set():
                raise InterruptedError
            if part:
                answer += part
                yield part
        if not answer.strip():
            raise ValueError("Empty completion. Try another prompt or model.")
        self.history = self.history[-4:] + [
            user,
            {"role": "assistant", "content": answer},
        ]
