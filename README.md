# Eighty

C++17 desktop app template — threading, UI (SDL2 + OpenGL + ImGui), database, networking (HTTP, WebSocket, ENet UDP), screen streaming, and AI chat. Use as a starting point for desktop tools, client-server apps, or real-time dashboards.

## Quick Start
![UI Screenshot](docs/UI_SS.png)
### Prerequisites

- **CMake** >= 3.20
- **C++17 compiler** — MSVC 2019+ (Windows) or GCC 8+ (Linux)
- **vcpkg** — installed or let the setup script bootstrap it
- **Git**

### 1. Setup

```bash
# Linux/macOS
./dev_env/setup-dev.sh

# Windows
dev_env\setup-dev.bat
```

### 2. Build

```bash
# Linux/macOS
./dev_env/build.sh              # GUI client
./dev_env/build.sh --server     # Headless server
./dev_env/build.sh --all        # Everything
./dev_env/build.sh --release    # Release mode

# Windows
dev_env\build.bat               # Same flags
```

Output binaries:
- `src/build/Entry/Entry(.exe)` — GUI client
- `src/build/Server/eighty-server(.exe)` — headless server

### 3. Configure

```bash
cp dev_env/setup_env.sh .env.sh   # Linux/macOS
copy dev_env\setup_env.bat .env.bat  # Windows
# Edit with your API keys, then source it
```

### 4. Run

```bash
# GUI client
./build/Entry/Entry

# Headless server
./build/Server/eighty-server
```

## Platform Support

| Platform | GUI | Server | Compiler |
|----------|-----|--------|----------|
| Windows | Yes | Yes | MSVC 2019+ |
| Linux x86_64 | Yes | Yes | GCC 8+ / Clang 7+ |
| Linux ARM | No | Yes | GCC 8+ |
| macOS | Untested | Untested | Apple Clang |

GUI requires SDL2 + OpenGL 3.3. ARM devices (Raspberry Pi) support headless server only.

## What's Included

- **Chat Panel** — AI chatbot with conversation history (Claude API or CLI)
- **Dashboard** — Metrics, thread status, telemetry, environment editor
- **Screen Viewer** — Local/remote screen capture with H.264 + Opus streaming
- **3-Tier Architecture** — UI Client, Server relay, Host Client (operator)
- **REST API** — `/api/status`, `/api/chat`
- **Database** — SQLite with auto-migrations on first run

## Docs

Detailed architecture, code walkthroughs, and reference:

- **[docs/CODE.md](docs/CODE.md)** — Source structure, architecture, patterns
- **[docs/AUDIO.md](docs/AUDIO.md)** — Audio capture and speech recognition
- **[docs/DB.md](docs/DB.md)** — Database schema and migrations
