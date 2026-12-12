Starve2 C++ Game Server (1:1 mechanics, 8 TPS)

== Dependencies (Ubuntu / Debian) ==
sudo apt update
sudo apt install -y g++ make git zlib1g-dev libcurl4-openssl-dev libssl-dev nlohmann-json3-dev

== Build uWebSockets / uSockets ==
git clone --recursive https://github.com/uNetworking/uWebSockets.git
cd uWebSockets/uSockets && make && cd ../..

== Compile ==
g++ -O3 -std=c++17 server.cpp \
  -I./uWebSockets/src \
  -I./uWebSockets/uSockets/src \
  ./uWebSockets/uSockets/uSockets.a \
  -lz -lcurl -lcrypto -pthread -o server

== Maps ==
Included in ./maps/:
- default.json  (normal / vampire, 230x300)
- forest.json   (forest)
- seafarm.json  (seafarm)

== Notes (standalone / no API) ==
- Target platform: Linux (<arpa/inet.h>, POSIX signals).
- Join token verification is disabled automatically if NODE_SECRET is not set (or pass --no-join-token) — no code changes needed to connect without the API.
- If connecting many local clients/bots over WebSocket from 127.0.0.1, adjust or bypass the per-IP limits in net_admit() (NET_MAX_CONN_PER_IP, NET_NEW_CONN_BURST, NET_NEW_CONN_PER_SEC).
- Check main() for CLI flags / env vars (port, map path, mode, API heartbeat).