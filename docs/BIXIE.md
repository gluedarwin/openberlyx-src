# Bixie on OpenBerlyx

Click the orb, select Bixie from the launcher, press Super+B or Ctrl+Alt+B, or run `bixie` in Terminal. The same command is in `/bin`. Use Ctrl+Alt+B if another desktop intercepts the Super key.

Try `time`, `system info`, `network status`, `list documents`, `read notes.txt` or `open files`. Only explicit user requests trigger these actions. Generated text cannot launch programs.

## Local inference

Click **Bixie 190M → Download**. The notification bell shows progress while the desktop remains usable. The OS fetches the pinned checkpoint over TLS and checks the full SHA-256 digest. It needs a working network, an accurate clock, CPU random number support and at least 1.5 GiB of RAM with a usable firmware range above 1 GiB. The supplied launchers use 2 GiB.

The decoder runs on the guest CPU. It uses a 128-token context and generates up to 64 tokens in response to a single question. The [FloatLM 190M](https://huggingface.co/SpectraSuite/FloatLM_190M) base model can make factual errors. This release supports one model. A software-emulated CPU can take a minute or more to answer. Stop cancels the active job.

Weights occupy 381,093,344 bytes of session memory. Reboot clears them. To reuse a previously downloaded checkpoint, start the shell launcher with `OB_MODEL=/absolute/path/model.safetensors sh run.sh`. The loader passes raw data into RAM. The guest checks the digest again before using it. The pinned source revision, tokenizer and hashes are in `tools/bixie/catalog.json`. Rebuild the token tables with `python3 tools/bixie/prepare.py /path/to/snapshot`.

## Audio

Start with a compatible AC’97 input/output device. For example, use `OB_AUDIO=alsa sh run.sh` on a machine with an available ALSA backend. Click **Mic** and speak each wake phrase as prompted, leaving a short pause between phrases.

1. Bixie
2. Hey Bixie
3. Wake up Bixie daddy’s home

The popup can close while listening. The shelf shows when capture is enabled. Click **Mute** to stop recording and clear the templates. A local frequency matcher can reopen the popup for a trained voice. Type the request after waking. This is limited wake detection without general speech transcription. Spoken replies use an experimental English formant synthesizer. Recognition accuracy and intelligibility on physical hardware have not been verified.

## Networking

OB uses its own lwIP stack, RTL8139 and full-speed OHCI USB drivers. Connect a tether before boot, enable USB tethering on the phone, then check **F6 → Network Manager**. RNDIS was tested with a virtual USB Ethernet device. CDC ECM and iPhone legacy/NCM operation require compatible hardware. OB does not implement iPhone trust pairing, USB host controllers other than OHCI, or direct Wi-Fi radio association. A phone or Ethernet bridge can provide an upstream Wi-Fi connection. There is no host network-management helper.
