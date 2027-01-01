The speech model (`en.tzf`) and the finder of speech (`vad.onnx`) are put here by `python3 tools/speech.py fetch`; they are not in git.
Which ones, and their SHA-256: `companion/speech.json`.

- `en.tzf`: TinyASR (Apache 2.0), https://github.com/dkaraush/tinyasr. Trained mainly on YODAS v3 (ESPnet, CC BY 3.0).
- `vad.onnx`: Silero VAD (MIT, (c) 2020-present Silero Team), https://github.com/snakers4/silero-vad.
