# Bixie on OpenBerlyx

Press **Super+B** or **Ctrl+Alt+B**, click the orb, or type `bixie` in Terminal. Try `time`, `system info`, `network status`, `list documents`, `read notes.txt` or `open files`. These commands work without a chat model. Generated text cannot launch programs.

## Voice

1. Use a compatible AC’97 input and output device. In QEMU on a machine with ALSA, run `OB_AUDIO=alsa sh run.sh --live`. An audio backend is required for both playback and capture.
2. Open the model menu at the top right. Choose **Download English** and wait for **English voice ready**. Return to chat.
3. Click **Talk** and ask a question in English. Speak for up to 15 seconds. A pause of about 700 ms ends the question. Click **Talk** again to finish early. Responses are spoken while the microphone is enabled.
4. For hands-free operation use **Mic** and follow the three training prompts. Say “Bixie”, “Hey Bixie” and “Wake up Bixie daddy’s home”, pausing after each. Wait until the panel says it is listening for wake phrases. Close the panel, repeat one phrase, wait for the panel to reopen and ask your question. If Talk has already enabled the microphone, training prompts appear between questions.
5. **Mute** stops the worker, clears the templates and turns off capture. Closing the panel alone leaves listening enabled. The shelf indicates when the mic is on.

The three examples train a speaker-dependent acoustic matcher. A different speaker or room can require retraining. The samples are learned as spoken, so avoid background conversation when training. False matches and incorrect transcripts are possible. A wake match can start recording a question, and recognized commands can operate desktop apps. Keep the microphone off in untrusted environments.

The OB audio driver samples mono speech at 16 kHz. A private channel connects Bixie to the bundled user-mode PocketSphinx 5.0.4 and Flite 2.2 worker. Short status questions also get a second pass with a small grammar. Speech and replies stay on the device. Recognition is English only. The 29,183,301-byte English pack is a pinned distribution archive. OB checks its SHA-256 and extracts only the dictionary, language model and acoustic data. No Python runtime is needed. See [voice licenses](../vendor/voice/) and [worker build](../tools/voice/rebuild.sh).

## Local inference

Click the current model name and select **Download**. Scroll or click **Larger** to reach the larger models. **Low RAM** means that the firmware did not report a suitable contiguous range. Progress appears in notifications. **Stop** cancels a download or generation. Choose a different model to replace the active model. Weights, English data and voice templates live in session RAM and are lost on reboot.

| Model in Bixie | Bytes of weights | Minimum launcher RAM in MiB |
| --- | ---: | ---: |
| 190M | 381,093,344 | 1,536 |
| 0.5B | 352,972,352 | 1,536 |
| 1.5B | 937,535,744 | 3,072 |
| 3B | 1,828,486,304 | 6,144 |
| 7B | 4,444,121,792 | 8,192 |
| 14B | 8,544,268,416 | 12,288 |
| 32B | 18,711,010,176 | 22,528 |

The launcher defaults to 2 GiB. For the largest entry allow at least 24 GiB of real guest RAM, plus memory for the host when applicable. Software CPU emulation can take several minutes for a small question and is impractical for large models. Inference runs on the OB CPU. There is no host inference endpoint, account or cloud service.

The [190M base model](../tools/bixie/catalog.json) uses a 128-token context. The [six instruction models](../vendor/bixie/qwen.json) are Qwen2.5 Instruct Q4_0 GGUF checkpoints. The OB decoder handles these exact files with a 384-token context, up to 260 user tokens and up to 112 generated tokens per question. The prompt is truncated at the limit. Verify upstream model terms before redistribution. The ISO contains no chat weights.

Downloads require correct time, working DNS, HTTPS and hardware randomness. The guest verifies the complete file digest before decoding. Alternatively, set `OB_VOICE` to the absolute path of the exact [English archive](https://files.pythonhosted.org/packages/be/63/e91c6c77a6af3049fd168e42cae868bad71e2248a8f7a3cfedfe50d95f6c/pocketsphinx-5.0.4-cp311-cp311-manylinux_2_17_x86_64.manylinux2014_x86_64.whl) and `OB_MODEL` to a pinned checkpoint. The launcher's optional loader copies raw data to guest RAM. OB still authenticates and processes it.

```sh
OB_RAM_MB=2048 OB_VOICE=/path/to/english.whl OB_MODEL=/path/to/0.5B.gguf OB_AUDIO=alsa sh run.sh --live
```

## Networking

OB uses lwIP, its RTL8139 driver and one preferred USB network device. Plug directly into a full-speed OHCI root port. Connect or disconnect while running and check **F6** for DHCP status. Removing the USB adapter restores wired Ethernet when present. A virtual RTL8139 in QEMU provides guest Ethernet only. It does not expose the physical wireless radio.

* **Wi-Fi** uses a managed RNDIS 802.11 USB adapter. Choose **Scan**, pick a network, enter the WPA2 Personal passphrase and click **Join**. Open networks and WPA2 Personal with CCMP are implemented. The driver requires a compatible radio and secure random numbers for WPA2. It does not support WPA3, enterprise Wi-Fi or internal PCIe radios. The [USB ID list](../drivers/radio.h) includes Linksys WUSB54GSv2 (13b1:0014) and Belkin F5D7051 (050d:011b).
* **Android** requires USB tethering enabled on the phone and a supported RNDIS, CDC ECM or CDC NCM interface. A charging-only cable will not work.
* **iPhone** requires Personal Hotspot and an exposed Apple Ethernet interface. OB handles legacy framing, Apple NCM reception and carrier changes. It cannot create a trust pairing. An iPhone that requires pairing before exposing the link will not connect.
* xHCI, EHCI and external USB hubs are outside this driver. Most recent computers require xHCI. A phone also has to support full-speed operation.

## Verification

Run the following from the source root after building the BIOS ISO. The voice test uses ALSA and FFmpeg with the flite input source to supply a prerecorded microphone fixture. The recognition, wake matching, response and synthesis run inside OB.

```sh
make test-radio
python3 tests/usb_tether.py
python3 tests/usb_replug.py
python3 tests/bixie.py
OB_VOICE=/path/to/english.whl python3 tests/bixie_voice.py
```

The USB and WPA2 fixtures exercise descriptor parsing, framing and the station handshake. The emulated RNDIS test includes a real DHCP lease, HTTP transfer and hot-plug fallback. Physical radios, phones and microphone quality remain unverified. The 190M and 0.5B models have generated responses. The other model layouts were checked against pinned headers. A 24 GiB guest exposed the 32B memory range. Full generation on 1.5B through 32B remains untested.
