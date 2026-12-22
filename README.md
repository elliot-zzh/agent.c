# agent.c

A lightweight terminal AI agent written in C11. Connects to OpenAI-compatible chat completion APIs with built-in shell execution and local skill loading (`~/.agents/skills`).

## Requirements

- CMake 4.2 or newer
- A C11 compiler (GCC, Clang, AppleClang, or MSVC)
- libcurl (`cJSON` is vendored under `external/cJSON`)

## Build

```sh
cmake -S . -B build
cmake --build build
```

Using presets:

```sh
# macOS
cmake --preset macos
cmake --build --preset macos

# macOS (Release)
cmake --preset macos-release
cmake --build --preset macos-release
```

```powershell
# Windows (requires VCPKG_ROOT)
cmake --preset windows
cmake --build --preset windows

# Windows (Release)
cmake --build --preset windows-release
```

## Configuration

Create a 3-line config file:

```text
https://api.deepseek.com
sk-your-api-key
deepseek-flash
```

1. Base URL (without trailing `/v1`; trailing `/` is optional)
2. API key (no spaces)
3. Model ID

## Usage

```sh
./build/agent -c config.txt
./build/agent -c config.txt -r session.hist
```

Flags:

- `-c, --config <path>` — path to config file (required)
- `-r, --resume <path>` — path to a session history file
- `-v, --version` — print version

### Interactive Commands

- `/new [path]` — start a new session, or switch to/resume `path`
- `/model [id]` — view or change the current model
- `/thinking [level]` — view or set `reasoning_effort` (e.g. `low`, `medium`, `high`)
- `/status` — show token usage and cache hit rate
- `/quit` or `/exit` — exit

Any other input is sent to the model.

## License

Licensed under the [MIT + NO CLAUDE License (MITNC-1.0)](LICENSE) (`SPDX-License-Identifier: LicenseRef-MITNC-1.0`).
Third-party code under `external/` (such as cJSON) remains under its own license.
