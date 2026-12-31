"""Generate per-segment narration using edge-tts (US English neural voice)."""
import asyncio
import json
import edge_tts
from mutagen.mp3 import MP3

# en-US-GuyNeural = neutral male US voice (Silicon Valley style)
VOICE = "en-US-GuyNeural"
RATE = "+0%"  # natural pace

SEGMENTS = [
    {"id": "intro", "text": "Introducing eNI. The embedded neural interface framework."},
    {"id": "f1", "text": "Feature one. Cross-Platform Neural IO. Unified API connects to EEG, EMG, and BCI hardware from any vendor."},
    {"id": "f2", "text": "Feature two. Real-Time Signal Processing. DSP pipeline processes neural data at millisecond precision with configurable filters."},
    {"id": "f3", "text": "Feature three. Hardware Abstraction Layer. Swap sensors without changing application code using pluggable driver modules."},
    {"id": "arch", "text": "Under the hood, eNI is built with C, DSP, and ARM CMSIS. The architecture flows from Sensor HAL, to DSP Pipeline, to Feature Extract, to Classifier, to Output."},
    {"id": "cta", "text": "eNI. Open source and cutting edge. Visit github dot com slash embeddedos-org slash eNI."}
]


async def generate():
    durations = {}
    audio_files = []

    for seg in SEGMENTS:
        filename = f"seg_{seg['id']}.mp3"
        communicate = edge_tts.Communicate(seg["text"], VOICE, rate=RATE)
        await communicate.save(filename)
        dur = MP3(filename).info.length
        durations[seg["id"]] = round(dur + 0.5, 1)
        audio_files.append(filename)
        print(f"  {seg['id']}: {dur:.1f}s -> padded {durations[seg['id']]}s")

    with open("durations.json", "w") as f:
        json.dump(durations, f, indent=2)

    # Concatenate, with silence after each segment up to its padded duration:
    # promo_scene.py gives every scene that long.
    import subprocess
    inputs, pads, labels = [], [], []
    for i, (af, dur) in enumerate(zip(audio_files, durations.values())):
        inputs += ["-i", af]
        pads.append(f"[{i}:a]apad=whole_dur={dur}[a{i}]")
        labels.append(f"[a{i}]")
    concat = "".join(labels) + f"concat=n={len(labels)}:v=0:a=1[out]"

    subprocess.run([
        "ffmpeg", "-y", *inputs, "-filter_complex", ";".join(pads + [concat]),
        "-map", "[out]", "narration.mp3"
    ], check=True)

    total = sum(durations.values())
    print(f"\nVoice: {VOICE}")
    print(f"Total narration: {total:.1f}s")
    print(f"Durations: {json.dumps(durations)}")


asyncio.run(generate())
