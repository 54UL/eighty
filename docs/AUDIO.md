Interfaces (Strategy Pattern)

┌───────────────────┬─────────────────────────────────────────────────────────────────────┐
│     Interface     │                               Purpose                               │
├───────────────────┼─────────────────────────────────────────────────────────────────────┤
│ IAudioCapture     │ Audio capture abstraction — Start/Stop/ReadSamples/EnumerateDevices │
├───────────────────┼─────────────────────────────────────────────────────────────────────┤
│ ISpeechRecognizer │ STT abstraction — Initialize/FeedSamples/Flush/Reset                │
└───────────────────┴─────────────────────────────────────────────────────────────────────┘

Audio Backends (4 implementations)

┌──────────────────┬─────────────────────────────┬──────────────────────────────────────────────────────────────┐
│     Backend      │           Status            │                            Notes                             │
├──────────────────┼─────────────────────────────┼──────────────────────────────────────────────────────────────┤
│ SDL2AudioCapture │ Fully implemented (default) │ Uses SDL2 capture callback + ring buffer, already in project │
├──────────────────┼─────────────────────────────┼──────────────────────────────────────────────────────────────┤
│ WasapiCapture    │ Fully implemented           │ Windows native, supports mic AND system audio loopback       │
├──────────────────┼─────────────────────────────┼──────────────────────────────────────────────────────────────┤
│ MiniAudioCapture │ Stub                        │ Enable: add miniaudio.h + HAS_MINIAUDIO                      │
├──────────────────┼─────────────────────────────┼──────────────────────────────────────────────────────────────┤
│ PortAudioCapture │ Stub                        │ Enable: vcpkg install portaudio + HAS_PORTAUDIO              │
└──────────────────┴─────────────────────────────┴──────────────────────────────────────────────────────────────┘

STT Engines (2 implementations)

┌───────────────────┬─────────────────┬───────────────────────────────────────────────┐
│      Engine       │     Status      │                     Notes                     │
├───────────────────┼─────────────────┼───────────────────────────────────────────────┤
│ VoskRecognizer    │ Ready (default) │ Enable: download libvosk + model + HAS_VOSK   │
├───────────────────┼─────────────────┼───────────────────────────────────────────────┤
│ WhisperRecognizer │ Ready           │ Enable: add whisper.cpp + model + HAS_WHISPER │
└───────────────────┴─────────────────┴───────────────────────────────────────────────┘

Services

- AudioService — Manages backend registration/selection, delegates to active backend
- SpeechService — Manages STT engines, runs listen loop on worker thread, polls audio → feeds STT → produces transcribed text

UI Integration (Settings panel)

- Audio Capture section: live status (color-coded), level meter (dB), backend selector, device selector, all-backends status tree
- Speech Recognition section: live status, partial text display ("Hearing: ..."), engine selector, Start/Stop button, all-engines status tree
- Transcribed text auto-feeds into ChatPanel input
- Everything visible at a glance — designed for use under stress

Flow

Mic/System Audio → IAudioCapture → AudioService → SpeechService → ISpeechRecognizer → text → ChatPanel

To activate STT:

1. Download Vosk: get libvosk + a model (e.g. vosk-model-small-en-us-0.15) into config/models/vosk/
2. Add HAS_VOSK define to CMake and link libvosk
3. In Settings → Speech Recognition → "Start Listening"
