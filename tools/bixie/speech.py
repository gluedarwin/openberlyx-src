"""Local, opt-in voice. Only transcripts after wake-up leave this process."""

import json
import queue
import re
import time
import zipfile

from models import ROOT, fetch

NAME = "vosk-model-small-en-us-0.15"
# English Vosk has no entry for Bixie. Use phonetic spellings of "beeks-ee".
NAMES = ("beak see", "beaks e")
PHRASES = [
    pattern.format(name)
    for name in NAMES
    for pattern in ("{}", "hey {}", "wake up {} daddy's home")
]
WAKE = re.compile(r"^(?:hey |wake up )?(?:" + "|".join(NAMES) + r")(?: daddy's home)?$")


def is_wake(text):
    # Accept an uncertain trailing clause only after the entire wake-up prefix.
    if text.startswith("wake up "):
        text = text.removesuffix(" [unk]")
    return bool(WAKE.fullmatch(text))


def recognizers(path):
    import vosk

    vosk.SetLogLevel(-1)
    model = vosk.Model(str(path))
    return (
        vosk.KaldiRecognizer(model, 16000, json.dumps(PHRASES + ["[unk]"])),
        vosk.KaldiRecognizer(model, 16000),
    )


def listen(send, stop, speaking):
    try:
        import sounddevice as sd

        if not (ROOT / NAME / "am/final.mdl").exists():
            send("MIC Preparing offline voice model")
            archive = ROOT / "voice.zip"
            fetch(
                archive,
                "https://alphacephei.com/vosk/models/" + NAME + ".zip",
                41205931,
                "30f26242c4eb449f948e42cb302dd7a686cb29a3423a8367f99ff41780942498",
                lambda n: None,
                stop,
            )
            with zipfile.ZipFile(archive) as z:
                z.extractall(ROOT)
        wake, command = recognizers(ROOT / NAME)
        audio = queue.Queue(20)

        def callback(data, *_):
            if not audio.full() and not speaking.is_set():
                audio.put_nowait(bytes(data))

        with sd.RawInputStream(
            samplerate=16000,
            blocksize=1600,
            dtype="int16",
            channels=1,
            callback=callback,
        ):
            send("MIC Listening for Bixie")
            until = 0
            while not stop.is_set():
                try:
                    frames = audio.get(timeout=0.3)
                except queue.Empty:
                    continue
                if until and time.monotonic() > until:
                    until = 0
                    command.Reset()
                    send("MIC Listening for Bixie")
                rec = command if until else wake
                if not rec.AcceptWaveform(frames):
                    continue
                text = json.loads(rec.Result())["text"].strip()
                if not text:
                    continue
                if until:
                    send("HEARD " + text[:300])
                    send("MIC Listening for Bixie")
                    until = 0
                elif is_wake(text):
                    send("WAKE")
                    send("MIC Listening for a question")
                    until = time.monotonic() + 12
    except Exception as e:  # noqa: BLE001 - PortAudio and Vosk raise backend-specific errors
        send("MIC Voice unavailable · " + type(e).__name__)
