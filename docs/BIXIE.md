# Bixie

Pronounce it “beeks-ee”. Open the dotted blue orb beside the launcher, press **Super+B**, search the launcher or type `bixie` in Terminal. Esc dismisses the popup. The plus sign starts a new conversation. Use the mouse wheel or arrow keys to review long replies.

## What runs where

The popup, keyboard and pointer handling, file previews, app launching, system queries and Ethernet drivers run on the OpenBerlyx kernel. They work without a host helper. Try `open files`, `open terminal`, `open editor`, `open network manager`, `network status`, `system info`, `what time is it`, `list documents` or `read notes.txt`. File previews are limited to readable text in Documents and the first 8 KiB. The model never receives these previews. Responses cannot execute shell commands.

Conversational inference, weight storage, microphone capture and speech synthesis use the same computer running QEMU. The helper uses an inherited socket connected to the guest's second serial port. It exposes no listening network port. OB enables that channel only when the launcher explicitly advertises it. Standalone bare-metal boots and Run.cmd currently provide desktop commands only.

## Local AI setup

On a Debian or Ubuntu QEMU host, install the following prerequisites. Python 3.11 or 3.12 is recommended.

```sh
sudo apt install python3-venv python3-dev build-essential cmake libportaudio2 espeak
```

From the extracted OpenBerlyx product folder, run the setup once. When working from source, run these commands from `tools/` after building the ISO.

```sh
sh bixie/setup.sh
sh run.sh --bixie
```

The setup creates a local virtual environment and compiles the CPU inference library. Future `sh run.sh` launches use it automatically. Use `--no-bixie` to detach the helper. Use `--offline` to disable guest networking, Wi-Fi control and helper downloads while retaining installed models.

1. Open Bixie and press the model name at the top.
2. Choose **Download** next to a model. Start with **Bixie 360M** for chat. Downloads are account-free and may be subject to upstream bandwidth limits. The weights are separate from the OS image.
3. Wait for the transfer and SHA-256 verification. **Stop** interrupts a transfer or generation. Select the model again to resume a partial download. **Use** changes the active model and clears the conversation.
4. Type a question and press Enter. Responses stream into the popup. The helper keeps recent exchanges in memory. It never sends prompts to a hosted inference API.

Weights live in `~/.local/share/openberlyx/bixie` on the QEMU host. Set `BIXIE_HOME` to choose another directory. The selected model persists across launches. Provide more free RAM than the weight size, plus memory for OB, the host and inference. The largest option needs roughly 20 GB of disk and a high-memory machine. All seven endpoints were checked. Only 190M and 360M were run in this release's tests.

| Display name | Download | Source and role |
| --- | ---: | --- |
| Bixie 190M | 383 MB | [FloatLM 190M](https://huggingface.co/SpectraSuite/FloatLM_190M), base completion model. Limited instruction following. |
| Bixie 360M | 271 MB | [SmolLM2 Instruct](https://huggingface.co/bartowski/SmolLM2-360M-Instruct-GGUF), compact chat |
| Bixie 0.5B | 398 MB | [Qwen2.5 Instruct](https://huggingface.co/bartowski/Qwen2.5-0.5B-Instruct-GGUF) |
| Bixie 1.5B | 986 MB | [Qwen2.5 Instruct](https://huggingface.co/bartowski/Qwen2.5-1.5B-Instruct-GGUF) |
| Bixie 7B | 4.68 GB | [Qwen2.5 Instruct](https://huggingface.co/bartowski/Qwen2.5-7B-Instruct-GGUF) |
| Bixie 14B | 8.99 GB | [Qwen2.5 Instruct](https://huggingface.co/bartowski/Qwen2.5-14B-Instruct-GGUF) |
| Bixie 32B | 19.85 GB | [Qwen2.5 Instruct](https://huggingface.co/bartowski/Qwen2.5-32B-Instruct-GGUF) |

Bixie is the local display name. Model authorship and Apache 2.0 license metadata are preserved in the catalog. The 190M engine uses NumPy, a bounded key/value cache and the original tokenizer. The larger models use llama.cpp with Q4_K_M weights and a 2,048-token context.

## Voice

Launch with `OB_VOICE=1 sh run.sh --bixie` to allow microphone access. The first run downloads and verifies the 41 MB English Vosk model. A green dot on the shelf orb indicates listening. Say **Bixie**, **Hey Bixie**, or **Wake up Bixie, daddy’s home**. Pause for the popup, then ask one question within 12 seconds. Speak the wake phrase again for another turn. **Mute** stops listening. Closing the popup keeps wake detection enabled. Omit OB_VOICE to keep the microphone off for the entire session.

Recognition runs locally and requires a 16 kHz mono capture source. Spoken answers use eSpeak when present. The recognizer uses phonetic spellings and can miss speech or react to similar sounds. The test used synthesized speech. Live microphones and speaker feedback were not tested.

## Networks

- **LAN** uses the RTL8139 adapter and the guest DHCP client. F6 shows the lease and packet counts.
- **Wi-Fi** uses the host's Linux NetworkManager. Start from an interactive terminal with `OB_WIFI=1 sh run.sh --bixie` and `nmcli` installed. In F6 choose Wi-Fi, pick an access point and confirm in the host terminal. Enter credentials there if prompted. This changes the host connection, shared by QEMU through NAT. There is no bare-metal PCI Wi-Fi driver in this build.
- **Android USB** uses a native RNDIS transport on a full-speed OHCI root port. Enable tethering before boot and expose the phone to OB. The USB adapter takes precedence over RTL8139. QEMU usb-net passed a DHCP and HTTP transfer test. Phones using NCM and xHCI-only controllers are unsupported.
- **iPhone USB** has an experimental legacy ipheth transport for an already trusted phone exposing the Ethernet interface. Pairing, modern NCM and hotplug are unavailable. For current phones, establish USB tethering on the host before starting QEMU so the guest shares that connection.

The launcher does not automatically pass through physical devices. Direct phone and Wi-Fi hardware tests are outstanding.
