# Starve2.io — 1:1 Starve.io Remake (Full Source Code)

![Starve2.io Preview](preview.png)

Full source code of **Starve2.io** — a 1:1 reverse-engineered recreation of the original Starve.io built from scratch in C++.

🎮 **Live Demo:** https://starve2.io

## Features
- **1:1 Mechanics:** movement physics, collisions, mount inertia, working door glitch, exact mob AI & timers, crafting, quests, gauges, and combat.
- **Classic Balance:** no forest crocodiles, no tribes, no colored towers, no coal, and no 15s mob aggro reset outside biomes.
- **4 Ready Modes:** `Normal`, `Vampire`, `Forest` (with procedural map generator), and `Sea Farm`.

## Repository Structure
- `game/` — C++17 WebSocket game server (`uWebSockets`), maps, tools, and build instructions (`README.txt`).
- `api/` — Backend API (account import, `/list` server list, leaderboards, join tokens).
- `frontend/` — Raw JS client sources and build script (`build.js`).
- `static/` — Prebuilt web client ready to serve.

## Getting Started
Each component contains its own setup/build notes inside its folder.

## Note
This repository is an archival public release. No active maintenance, updates, or technical support are provided. Do whatever you want with the code — host your own servers, build custom modes, or study the protocol.