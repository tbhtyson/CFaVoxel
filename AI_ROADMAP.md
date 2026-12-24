# AI_ROADMAP.md — CFAVoxel development roadmap

> ## ⚠️ AI-GENERATED — the only AI-authored area of this project
>
> This file was drafted by an AI coding agent (pi) at the maintainer's request on
> 2026-12-21, working from the maintainer's own step list refined through discussion.
> **Everything else in CFAVoxel is human-authored.** Treat this document as planning
> material, not gospel: every protocol fact below was verified against upstream
> sources on that date (see § Sources), but Luanti's protocol drifts with releases —
> re-verify before relying on anything here.

**Project:** CFAVoxel (formerly Peranti) — a FOSS Luanti-compatible voxel client in C using SDL_GPU.
**Goal:** join real Luanti servers and play; later Android/iOS/Web builds; no ads, ever.

---

## How to use this file

- Steps are ordered with dependencies; each has **Build / Algorithms / Libraries / Quirks / Done when**.
- Step numbering: 1, 1.5, 2, 3, 4, 5(a/b/c), 6, 7, 8, 9, 9.5, 10–16. The mapping to the
  checklist in `README.md` is at the bottom.
- "Verified" = checked against `luanti-org/luanti` master (protocol 55, Luanti 5.18.x) or
  SDL 3.4.x source on 2026-12-21. File:line references are to those sources.

## Current state (2026-12-21)

- CMake scaffold works: SDL3 (static), SDL_shadercross, cglm, stb vendored; shaders
  (`tri.vert/frag`, `color.comp`) compiled by glslangValidator into embedded C arrays.
- No functionality yet (per README). Step 1 is essentially done; start at 1.5.
- Still to add as dependencies: zstd, a bignum/SHA-256 backend for SRP, audio decoding
  (for step 12), font rendering (step 9.5). See § Dependencies.

---

## Verified protocol quick reference

Ground truth: `src/network/networkprotocol.h` (packet spec), `src/network/mtp/` (transport),
`src/util/serialize.h` (endianness), `src/network/serverpackethandler.cpp` /
`clientpackethandler.cpp` (behavior).

- **Endianness: BIG-endian (network byte order) everywhere.** `serialize.h` uses
  `htobe16/32/64` for every `readU16/writeU16/readU32/writeU32`; the MTP header is written
  with `writeU32(protocol_id)`, so `0x4F457403` goes on the wire as `4F 45 74 03`.
- **The Luanti packet command field is u16 BE on the wire** — opcodes like `TOSERVER_INIT`
  (0x02) go out as `00 02`, even though every opcode fits in u8. Verified in
  `oldForgePacket`/`putRawPacket` (`networkpacket.cpp:510-524`, `23-37`); identical in
  5.18.1 and master. There is **no length prefix** inside the Luanti packet — the UDP
  datagram is the boundary. Full layer-by-layer anatomy: **B.9**.
- **Transport: UDP + MTP** (Minetest Transport Protocol), default port 30000. Not TCP.
- **Protocol version:** latest 55 (Luanti 5.18); engine floor 37 (`SERVER/CLIENT_PROTOCOL_VERSION_MIN`).
- **Key quirks (easy to get wrong):**
  - `TOSERVER_PLAYERPOS` is an **unreliable** packet; `TOSERVER_INTERACT` is reliable (comment at `client.cpp:1172`).
  - fov on the wire: `u8 fov = min(255, fov_radians × 80)` ("so pi fits into a u8", `client.cpp:1101`).
  - PLAYERPOS/INTERACT payloads are a pre-serialized movement blob appended via `putRawString`
    (u32 BE length + bytes) — `writePlayerPos()` at `client.cpp:1098-1130`.
  - Node/item def tables (`TOCLIENT_NODEDEF` 0x3a / `TOCLIENT_ITEMDEF` 0x3d) arrive
    **zstd-compressed**; so do media files and (configurably) mapblock data.
  - Formspec events have **no dedicated opcode**: they ride on `TOSERVER_INVENTORY_FIELDS`
    (0x3c) / `TOSERVER_NODEMETA_FIELDS` (0x3b) as key/value field maps (`client.cpp:1315-1347`).
  - wstrings are UTF-16 code units with surrogate handling (`networkpacket.cpp:133-199`).
  - Auth is **SRP**, negotiated via the `auth_mechs` bitmask in `TOCLIENT_HELLO` (see step 5).

---

## Step 1 — Environment, docs, license, test server

- [x] Toolchain: C11, CMake ≥ 3.20, SDL3 (≥3.2; currently 3.4.x), sanitizers, clang-format/tidy, CI.
- [x] **License decision:** clean-room → MIT. Note: Luanti's SRP code is **MIT**
      (portable — step 5), but its MTP/client code is LGPL-2.1 — reimplement MTP from the
      spec (`mtp/internal.h`), don't copy it, if you want a permissive license.
- [x] Stand up a **local Luanti test server** (`luanti-server`, UDP 30000) + the official
      client as your cross-check oracle.
- [ ] Read: `networkprotocol.h`, `mtp/internal.h`, `doc/protocol.txt` (2011 draft),
      `docs.luanti.org/for-engine-devs/network-protocol/`, `clientiface.h` ASCII diagram.

**Done when:** repo builds; local server reachable. *(Mostly done — repo scaffolding exists.)*

## Step 1.5 — Minimal MTP (reliable UDP)

**Build:** SDL3_net datagram sockets (decision recorded in A.8): `NET_CreateDatagramSocket(NULL,
0, props)` → `NET_SendDatagram` / `NET_ReceiveDatagram` (receive never blocks — drain it inside
the `SDL_WaitEventTimeout` window). Reference: `extern/SDL_net/examples/datagram.c`.
MTP sits directly on top. (Appendix A's raw-socket material is the educational foundation —
understand it, then let SDL3_net carry the plumbing.)

**Wire format (verified):** 7-byte base header — `u32 BE protocol_id (0x4F457403)`,
`u16 BE peer_id`, `u8 channel` (channels 0–2). Peer ids: 0 = `PEER_ID_INEXISTENT` (new
connections), 1 = `PEER_ID_SERVER`. Packet types: CONTROL (0), ORIGINAL (1, unreliable,
1-byte header), SPLIT (2), RELIABLE (3).

**Algorithms:**
- [ ] Connection setup: send RELIABLE with peer_id=0 → server answers `CONTROLTYPE_SET_PEER_ID`
      → use assigned id. `CONTROLTYPE_DISCO` to quit.
- [ ] RELIABLE: u16 seqnum (starts 65500, max 65535), per-channel send buffer, ACK-driven
      retransmit + in-order delivery queue.
- [ ] Retransmit backoff — verified constants in `mtp/impl.cpp`: min timeout 0.1 s, max 2.0 s,
      factor 2, scale base 1.5; `PING_INTERVAL` 5.0 s (PING→ACK gives RTT).
- [ ] SPLIT: 7-byte header (`u8 type, u16 seqnum, u16 chunk_count, u16 chunk_num`);
      reassembly buffer, silently discarded on timeout. Auto-split when payload >
      `chunksize_max = max_packet_size − 7 − 3` (`impl.cpp:1089`; `max_packet_size` comes from
      the `Connection` ctor — check the `createMTP` call for the MTU-derived value).

**Libraries:** none (raw sockets).

**Done when:** RELIABLE send/receive works against a real server.

## Step 2 — Hello handshake

**State machine:** MTP connected → `TOSERVER_INIT` (0x02) → `TOCLIENT_HELLO` (0x02) →
auth (step 5) → `TOCLIENT_AUTH_ACCEPT` (0x03) → `TOSERVER_INIT2` (0x11, empty) → active.
Denials: `TOCLIENT_ACCESS_DENIED` (0x0A: u8 reason, string custom reason, bool reconnect) /
`_LEGACY` (0x35).

**Field layouts (verified in networkprotocol.h):**
- `TOSERVER_INIT`: u8 serialization_ver, u16 unused (compression, "never implemented"),
  u16 min_proto (37), u16 max_proto, string name.
- `TOCLIENT_HELLO`: u8 deployed serialization ver, u16 unused, u16 deployed protocol ver,
  **u32 auth_mechs bitmask**, string unused.
- `TOCLIENT_AUTH_ACCEPT`: v3f unused, **u64 map seed**, **f32 recommended send interval**
  (plain float — verified read code), u32 sudo auth methods.

**Primitives:** all ints BE; string = u16 BE len + bytes; bool = u8; wstring = UTF-16.

**Quirks:** name charset/length validated server-side (`WRONG_CHARS_IN_NAME`); same-name
double connect → `ALREADY_CONNECTED`; honor the `reconnect` flag.

**Done when:** HELLO parsed; (after step 5) AUTH_ACCEPT + INIT2 against your local server.

## Step 3 — Rotating cube @ 60 fps

**SDL_GPU workflow:** `SDL_CreateGPUDevice` (SPIRV required) → `SDL_ClaimWindowForGPUDevice` →
`SDL_AcquireGPUSwapchainTexture` (vsync via swapchain present-mode params) →
`SDL_AcquireGPUCommandBuffer` → render pass → pipeline → buffers → `SDL_PushGPU*UniformData`.
Depth = 2D texture with depth-stencil-output usage.

**Shaders:** already wired via glslangValidator embedding; SDL_shadercross available for
runtime cross-compile (MSL/HLSL for mobile later).

**Math:** cglm (already vendored): perspective projection + MVP + yaw/pitch camera.

**Done when:** textured cube rotating, vsynced, measured 60 fps.

## Step 4 — Local voxel world (network-less)

**World:** 16×16×16 chunks (`MAP_BLOCKSIZE 16`, verified constants.h); structure-of-arrays:
u16 content + u8 param1/param2; chunk map via open-addressing hash.

**Algorithms:**
- [ ] Generation: octave Perlin/simplex noise (terrain + 3D-noise caves + biome noise);
      seeded per-chunk RNG for decor.
- [ ] Meshing v0: naive per-face quads (6-neighbor check, correct winding per direction).
      Then **greedy meshing** (per-axis slice masks, merge equal-attribute rectangles; caveat:
      AO breaks merging — merge only identical attributes; refs: 0fps/Lysenko parts 1–2, gedge.ca).
- [ ] **Ambient occlusion:** classic Minecraft 3-neighbor-per-vertex (side1/side2/corner → 0–3 → darken).
- [ ] **Smooth lighting:** 8-neighbor average per vertex. **Light propagation:** flood-fill BFS
      with attenuation (sunlight columns + torch BFS). Day/night = global uniform.
- [ ] **Picking: Amanatides–Woo DDA** (tMax/tDelta stepping; entry axis = face normal;
      place = hit+normal, remove = hit).
- [ ] **Collision:** AABB vs voxels, per-axis sweep (X→resolve, Y, Z), gravity/jump.
- [ ] **Culling:** per-chunk AABB vs 6 frustum planes (extract from VP), distance sphere;
      GPU backface culling.
- [ ] **Threading:** worker pool (SDL_Thread/pthreads), job queue, double-buffered chunk meshes
      with atomic publish — render thread never meshes or mallocs.

**Atlas:** stb (vendored) for PNG decode; POT atlas with gutters; nearest filtering (crisp, no bleed).

**Vertex format v0:** 3×f32 pos + packed u32 (face|ao|light|tile) — optimize in step 14.

**Done when:** 60 fps walking + place/break across 100+ chunks in a premade world.

## Step 5 — Auth (three mechanisms, negotiated via HELLO's bitmask)

- [ ] **5a — FIRST_SRP (new account; the "empty-password path"):** compute `x` from
      (salt, username, password), `v = g^x mod N` (NG-2048, SHA-256), send `TOSERVER_FIRST_SRP`
      (0x50: salt, verification_key, u8 `is_empty`). **The server just stores the verifier and
      accepts — no proof step** (trust-based registration; name-squatting is a server-policy
      issue). Server gate: `disallow_empty_password` → `EMPTY_PASSWORD` denial. Note: even the
      empty case needs one 2048-bit modular exponentiation.
- [ ] **5b — SRP-6a (existing account):** client `a`, `A = g^a mod N` → `TOSERVER_SRP_BYTES_A`
      (0x51: A + u8 `current_login_based_on` [0=legacy hash, 1=SRP]) → server
      `TOCLIENT_SRP_BYTES_S_B` (0x60) → client computes `u = H(A|B)`,
      `x = H(salt|H(I|":"|P))`, `S = (B − k·g^x)^(a + u·x) mod N`, `K = H(S)`, proof `M` →
      `TOSERVER_SRP_BYTES_M` (0x52) → server verifies → accept or `WRONG_PASSWORD`.
      **Match Luanti's exact derivations** — reference `src/util/srp.{h,cpp}` (MIT, Tom Cocagne's
      csrpg-gmp + est31; params verified: SHA-256, NG-2048, `serverpackethandler.cpp:1611`) and
      its caller `get_encoded_srp_verifier(playerName, password)` for the x-derivation.
- [ ] **5c — LEGACY_PASSWORD:** old base64-hash accounts only — defer.

**Libraries:** bignum + SHA-256: mbed TLS (Apache-2.0), libtomcrypt (Unlicense), or hand-rolled
2048-bit modexp (educational). Luanti's srp.cpp is MIT → portable if you swap its GMP backend.
Constant-time comparisons.

**Quirks:** servers with `default_password` set offer plain `AUTH_MECHANISM_SRP` with a
server-precomputed verifier — players must know the shared default password out-of-band.

**Done when:** register empty-password on local server (5a), then set a password and log in via SRP (5b).

## Step 6 — Version-gated parsing infrastructure

Negotiation itself happens in step 2 (min/max ∩ deployed). Now build the parser:

- [ ] **Table-driven field specs** (opcode → list of version-gated field types) + a small
      generator emitting C, or X-macros — avoids 100 hand-written `#if` ladders.
- [ ] Type system: u8–u64 BE, i16/i32, f32 BE, v2f/v3f, v2s16/v3s16, fixed-point blobs,
      string/wstring, u32-length raw blobs, version-conditional types
      (e.g., `v2x = v2f if proto ≥ 46 else v2s16` — netproto.h:562).
- [ ] Movement-blob special case: PLAYERPOS/INTERACT payloads built by `writePlayerPos()` then
      appended via `putRawString` (u32 BE len + bytes) — `client.cpp:1098-1130, 1167-1170`.

**Done when:** HELLO/AUTH_ACCEPT/ACCESS_DENIED parse correctly against 2+ Luanti versions (docker matrix).

## Step 7 — Media

**Three receive paths (verified):**
- `TOCLIENT_ANNOUNCE_MEDIA` (0x3c): u32 len + zstd-compressed name array + `char[20]` SHA-1
  per file + optional remote media URL.
- `TOCLIENT_MEDIA` (0x38): **bunches** — u16 total bunches, u16 bunch index, u32 file count,
  per file: u16 name len + name + u32 len + **zstd-compressed data**.
- `TOCLIENT_MEDIA_PUSH` (0x2C): per-file push (raw_hash, filename, callback_token, should_be_cached).

**Flow:** write to content-addressed cache (SHA-1 key, atomic tmp+rename) → `TOSERVER_HAVE_MEDIA`
(0x41: u8 count + u32 tokens) → `TOSERVER_CLIENT_READY` (0x43: major/minor/patch/reserved +
version string + **optional u16 formspec_ver** — verified in `handleCommand_ClientReady`).
`MEDIAFILE_MAX_SIZE` = 16.7 MB; big files ride MTP SPLIT.

**Textures:** PNG decode → upload on a worker (never render thread); LRU cache.

**Done when:** a real server's texture pack fully downloads and blocks render with correct textures.

## Step 8 — zstd + def tables (the real milestone is *parsing*)

`TOCLIENT_NODEDEF` (0x3a) / `TOCLIENT_ITEMDEF` (0x3d): u32 length + **zstd-compressed
serialized NodeDefManager/ItemDefManager** (verified). Decompress (libzstd, BSD-2-Clause), then
parse Luanti's **custom binary serialization format** — reference: Luanti's C++ serialize
functions + miney (Python) to cross-check.

- [ ] Build a C content registry: u16 server-assigned content_id → {name, drawtype, tiles
      (front/back/side, color, alpha), visual (cube/mesh/sprite), sounds, groups, light_source…}.
      Never hardcode IDs — the server assigns them.
- [ ] Drawtype → render-pass mapping: regular (opaque), glasslike/liquid (alpha/blend + animated
      UVs), likefire/plants (alpha-test via `discard`), nodebox, mesh (.obj parseable; .b3d harder
      → placeholder first), airlike (skip), flowing (animated UVs).
- [ ] ItemDefManager: stack sizes, wield visuals, place-mapping.

**Done when:** every block in a real game renders identically to the official client.

## Step 9 — Inventory + networked place/break

- **Server→client:** `TOCLIENT_ADDNODE` (0x21: v3s16 + u8 keep_metadata), `TOCLIENT_REMOVENODE`
  (0x22), `TOCLIENT_BLOCKDATA` (0x20: v3s16 + serialized mapblock blob — zstd per server config),
  `TOCLIENT_NODEMETA_CHANGED` (0x59).
- **Client→server: there is no direct place/break packet.** Edits go through
  **`TOSERVER_INTERACT` (0x39)**: u16 command, u8 action (InteractAction: start/punch/release/
  use/dig…), u16 item, u32 len + serialized **PointedThing** blob, then the movement blob
  (fixed-point: pos×100, speed×100, pitch×100, yaw×100, keyPressed u32, fov u8, wanted_range u8,
  camera flag). The server validates (privileges/protection/reach) and echoes back ADDNODE/REMOVENODE.
- [ ] **Prediction:** apply locally immediately; server echo confirms; on conflict, revert to
      server state (Luanti's pattern).
- [ ] **Inventory:** `TOCLIENT_INVENTORY` (0x27: serialized inventory-list blob + skip_wield_anim)
      — parse Luanti's inventory serialization (reference `src/inventory.cpp` + miney). Wield:
      `TOSERVER_PLAYERITEM` (0x37); moves: `TOSERVER_INVENTORY_ACTION` (0x31); node meta:
      `TOSERVER_NODEMETA_FIELDS` (0x3b: pos + formname + field map — fields are u16 count +
      per-field u16 klen/key/u16 vlen/value, verified server-side).
- [ ] Block-data acks: `TOSERVER_GOTBLOCKS` (0x24) / `TOSERVER_DELETEDBLOCKS` (0x25).

**Done when:** your place/break is visible to the official client on the same server, rollback intact.

## Step 9.5 — Formspecs

- **Receive:** `TOCLIENT_SHOW_FORMSPEC` (0x44: u16 command + u32 formspec + u16 formname),
  `FORMSPEC_PREPEND` (0x61), `INVENTORY_FORMSPEC` (0x42), `DETACHED_INVENTORY` (0x43).
  Declare your formspec version in CLIENT_READY ("v1 for clients older than 5.1.0-dev" — verified).
- **Send (verified `client.cpp:1315-1347`):** normal formspec events →
  **`TOSERVER_INVENTORY_FIELDS` (0x3c: formname + u16 field count + key/value pairs)**;
  node forms → `TOSERVER_NODEMETA_FIELDS` (0x3b). Events are key-value fields
  (button presses, field text).
- [ ] Build: formspec string parser (versioned syntax: sizes/background/image/button/checkbox/
      dropdown/field/textlist/table/pwdfield/list variants…), immediate-mode widget renderer
      (display list per frame, hit-test, focus), event emission.
- [ ] **Fonts:** stb_truetype (public domain, same stb family) + glyph atlas, or FreeType/SDL3_ttf.
- [ ] **Scope:** inventory UI (drag&drop, hotbar) is the hardest part — read-only grid + hotbar
      first. A minimal subset covers most server GUIs; full parity is a project of its own.

**Done when:** you can open a chest and click buttons in a modded-server GUI.

## Step 10 — Entities

- **Receive:** `TOCLIENT_ACTIVE_OBJECT_REMOVE_ADD` (0x31: removed ids; added = u16 id, u8 type,
  u32 len + init blob), `TOCLIENT_ACTIVE_OBJECT_MESSAGES` (0x32: per-object u16 id + u16 len +
  message blob). There is **no dedicated position packet** (verified against the full opcode
  enum) — position/state rides in these message blobs.
- **Parsing:** built-in fields are handled by `GenericCAO::processMessage`
  (`src/client/content_cao.cpp` — mesh, textures, hp, position…); mod-defined fields need the
  mod's format or an embedded Lua VM (Lua 5.1/LuaJIT — permissive; Luanti itself embeds LuaJIT).
  Unknown types → placeholder render.
- [ ] **Interpolation:** Luanti uses exponential smoothing toward target position
      (`PosTranslator`/`rot_interpolator` in content_cao.cpp) — copy that: keep target pos/velocity, lerp per frame.

**Done when:** dropped items + a common mob render and move smoothly on a real server.

## Step 11 — Send movement to server

- [ ] Send `TOSERVER_PLAYERPOS` (0x23) at the AUTH_ACCEPT recommended interval; it's an
      **unreliable packet** (verified comment `client.cpp:1172`). Payload = `writePlayerPos`
      blob (fixed-point) + `putRawString`. **fov quirk (verified `client.cpp:1101`):
      `u8 fov = min(255, fov_radians × 80)`.** wanted_range = ceil(blocks/16). Cache the blob
      and only send on change (`client.cpp:1127-1130` pattern).
- [ ] Receive: `TOCLIENT_MOVE_PLAYER` (0x34: v3f pos + f32 pitch/yaw — plain floats, verified
      read code), `MOVE_PLAYER_REL` (0x5d: relative correction), `PLAYER_SPEED` (0x2b: v3f added_vel).
- [ ] **Prediction:** simulate locally (step 4 controller); server corrections → snap if beyond
      epsilon, else smooth. The same movement blob rides inside INTERACT packets (server uses it
      for dig-reach checks).

**Done when:** walking on a real server is smooth for others and corrections don't desync you.

## Step 12 — Chat + world state

- [ ] **Chat:** `TOCLIENT_CHAT_MESSAGE` (0x2F: u8 ver, u8 type, u16+wstring sender, u16+wstring
      message [includes player name], u64 timestamp); send `TOSERVER_CHAT_MESSAGE` (0x32).
      wstring = UTF-16 w/ surrogates → convert to UTF-8 internally.
- [ ] **Day/night:** `TIME_OF_DAY` (0x29: u16 0–23999 + f32 speed), `SET_SKY` (0x4f),
      `SET_SUN/MOON/STARS` (0x5a–0x5c), `CLOUD_PARAMS` (0x54), `SET_LIGHTING` (0x63).
- [ ] **State:** `HP` (0x33), `BREATH` (0x4e), `PRIVILEGES` (0x41), `FOV` (0x36),
      `UPDATE_PLAYER_LIST` (0x56 → nametags), `LOCAL_PLAYER_ANIMATIONS` (0x51; v1 can use a
      static player mesh), `EYE_OFFSET` (0x52), `CAMERA` (0x48).
- [ ] **Sound:** `PLAY_SOUND` (0x3f: name, gain, type [local/positional/object], v3f pos in
      block-space, object_id, loop, fade, pitch, ephemeral, start_time) + `STOP_SOUND` (0x40) —
      needs an audio backend (SDL3 audio + miniaudio/dr_libs, permissive).
- [ ] **Optional:** particles (0x46/0x47/0x53/0x64), HUD (0x49–0x4d), mod channels
      (0x57/0x58 — tolerate/ignore initially).

**Done when:** chat works both ways, day/night syncs, positional sounds play.

## Step 13 — Fully compatible (end-to-end playable)

- [ ] Scripted session test (connect→auth→media→ready→move→edit→chat) on the local server;
      then public servers (ask owners before bot-style testing).
- [ ] Cross-check against the official client side-by-side.
- [ ] Reconnect logic (honor ACCESS_DENIED `reconnect`), settings persistence, packet-loss sim
      (`tc netem`), RTT display (MTP PING).

**Done when:** 30-min session on a public modded server, no crashes/desyncs.

## Step 14 — Optimize (performance targets from README)

**Targets:**
- PS3-class: **30 fps @ 8 mapblocks³ render distance**.
- i3-12100 + Arc B570: **60 fps @ 64 mapblocks³ render distance**.

**Profile first:** RenderDoc (MIT), Tracy, perf, SDL_GPU validation layers, ASan/UBSan CI.

**CPU:** greedy meshing, worker meshing, chunk memory pools/arenas, optional SIMD mask ops.

**GPU:** packed vertex format (quantized pos + attrs), atlas batching → 1 draw per chunk per
material class (opaque/alpha-test/transparent), merged draw calls; later: HZB occlusion,
meshlets, compute-shader lighting.

**Network:** mirror Luanti's reliability split (PLAYERPOS unreliable / INTERACT reliable);
zstd level tuning; batch node deltas; match MTP timers (PING 5 s; resend 0.1→2.0 s, ×2, scale 1.5 —
verified constants).

**Robustness:** bounds-checking deserializer that fails closed on every read; fuzz harness
(libFuzzer/AFL++) over packet + def-table + media parsers; chunk-cache LRU limits; malformed
packet → log+drop, never crash.

**Done when:** targets hit on the reference hardware, survives packet loss and fuzzing.

## Step 15 — Announcement + community + hangout server

Verified channels: **Libera IRC** (all official channels live there —
`docs.luanti.org/about/irc/`), **official Discord** (`discord.me/luanti`),
**forum.luanti.org** (announcements subforum for launch), community **Matrix** (IRC-bridged),
GitHub. See `luanti.org/en/get-involved/`.

**No-build hangout server:** no engine changes needed — run `luanti-server` with a minimal
game/mod that withholds dig/build privileges (or a protection mod); publish that small game on
**ContentDB** (ContentDB hosts content — games/mods/texture packs — not engines). CFAVoxel
hosting its own compatible server stays deferred.

**Done when:** repo + docs public, announcement posted, hangout server running.

## Step 16 — Android / iOS / Web release (no ads, FOSS)

- [ ] **Android:** SDL3 official; SDL_GPU = **Vulkan-only** (no GLES fallback — Vulkan-less
      devices are out). NDK + CMake, arm64-v8a (+x86_64 for emulator), INTERNET permission,
      touch controls (virtual stick + look), lifecycle/audio focus, scoped storage. Distribute:
      **F-Droid** + Play ($25) + direct APK.
- [ ] **iOS:** SDL3 officially supports iOS (verified: `src/main/ios`, IOS handling in SDL's
      CMake); SDL_GPU via **Metal**; shaders → MSL via SDL_shadercross (already vendored) at
      build; Xcode project via CMake. Distribution: App Store ($99/yr, Mac required) — a
      clean-room MIT/Apache engine avoids the (L)GPL friction that blocked official Luanti builds
      (MultiCraft — LGPL — proves App Store viability; CFAVoxel's ad-free FOSS positioning beats
      it); FOSS fallback: AltStore/Sideloadly sideloading, TestFlight for beta.
- [ ] **Web:** SDL3's WebGPU/Emscripten backend (`src/gpu/webgpu/`) → browser build.
- [ ] **Mobile perf:** reduced render distance, mobile vertex format, thermal frame cap.
- [ ] **Hard constraint: no ads, no spyware, source-available.** (Tracked as a project spec.)

**Done when:** playable on a real Android device, iPhone, and in a browser.

---

## Timeline (solo-dev estimates)

Assumptions: one developer, competent C, reading Luanti's source as the spec (the single
biggest accelerator — every quirk below is pre-verified against it), AI assistance for
research/docs. Hours are focused coding time; ranges cover debugging + learning curve.
**Full-time** ≈ 40 h/wk; **hobby** ≈ 10–15 h/wk. Step 1 is essentially done (see Current
state), so the effective start is Step 1.5.

| Step | Hours | Full-time | Hobby | What eats the time |
|---|---|---|---|---|
| 1 — Environment, docs, license, test server | 2–8 | done | done | — |
| 1.5 — Minimal MTP | 60–100 | 2–3 wk | 4–7 wk | retransmit/ACK correctness, fragmentation |
| 2 — Hello handshake | 30–50 | ~1 wk | 2–3 wk | INIT retry loop, state gating |
| 3 — Rotating cube @ 60 fps | 30–50 | ~1 wk | 2–3 wk | SDL_GPU pipeline + shaders (learning curve) |
| 4 — Local voxel world | 40–60 | 1–1.5 wk | 2–4 wk | chunk meshing, first renderer perf |
| 5 — Auth (5a/5b/5c) | 50–90 | 1.5–2.5 wk | 3–6 wk | bignum + SHA-256; matching Luanti's SRP derivations exactly |
| 6 — Version-gated parsing | 25–40 | ~1 wk | 2–3 wk | type system + generator |
| 7 — Media | 25–40 | ~1 wk | 2–3 wk | cache, bunch reassembly, texture upload |
| 8 — zstd + def tables | 30–50 | ~1 wk | 2–3 wk | **parsing Luanti's serialized defs is the real milestone** |
| 9 — Inventory + place/break | 40–70 | 1–1.5 wk | 3–5 wk | INTERACT/PointedThing, prediction |
| 9.5 — Formspecs | 50–90 | 1.5–2.5 wk | 4–6 wk | formspec spec is big (20+ widget types) + fonts |
| 10 — Entities | 30–50 | ~1 wk | 2–3 wk | message-blob parsing, interpolation |
| 11 — Send movement | 25–40 | ~1 wk | 2–3 wk | prediction + correction smoothing |
| 12 — Chat + world state | 30–50 | ~1 wk | 2–4 wk | audio backend included |
| 13 — Fully compatible | 40–70 | 1–2 wk | 3–5 wk | 30-min session on a real public server |
| 14 — Optimize | 50–80 | 1.5–2 wk | 3–6 wk | open-ended; biggest variance |
| 15 — Announcement + community | 10–20 | 2–5 d | 1–2 wk | — |
| 16 — Android / iOS / Web | 80–150 | 2–4 wk | 6–10 wk | three platforms + touch + store logistics |
| **Total** | **~650–1100 h** | **~16–28 wk (4–6.5 mo)** | **~10–25 mo** | |

### Cumulative milestones (focused full-time)

```
 wk 1        Step 1 done     environment + local test server (nearly complete)
 wk 1–3      Step 1.5        MTP: reliable delivery over UDP (invisible, huge)
 wk 3–4      Step 2          HELLO handshake against a real server
 wk 4–5      Step 3          rotating cube @ 60 fps (SDL_GPU skills banked)
 wk 5–6.5    Step 4          local voxel world — first "wow" (your own renderer)
 wk 6.5–8.5  Step 5          SRP auth — you can log into a real account
 wk 8.5–11.5 Step 6+7+8      parsing + media + def tables
 wk 11.5     ★ FIRST JOIN — a real server's world in your own renderer
 wk 11.5–15  Step 9+9.5      place/break, inventory, formspecs
 wk 15–17    Step 10+11+12   entities, movement, chat, sound
 wk 17–18.5  Step 13         ★ FULLY COMPATIBLE — 30-min session, public server
 wk 18.5–20  Step 14         optimization to the README targets
 wk 20–22    Step 15+16      announcement, hangout server, mobile/web
```

Hobby pace stretches everything ~2.5–3×; milestone order is unchanged, just spaced further.

### Risk notes

- **Steps 1.5 + 5 are ~25% of total effort and the biggest uncertainty** (distributed-systems
correctness bugs; crypto derivation matching). Budget the upper end; test with
  `NET_SimulateDatagramPacketLoss` early.
- **Step 9.5 (formspec) is the second surprise** — ship a minimal widget subset first.
- **Step 14 has the widest variance** (perf work is open-ended); the README targets are the
  definition of done, so it can't run away forever.
- **Step 16 is three platforms** — if mobile is the priority (the MultiCraft comparison),
  keep desktop-first anyway: SDL_GPU's Vulkan path is best-trodden on desktop, and everything
  ports from there.

## Dependencies

| Purpose | Pick | License | Status |
|---|---|---|---|
| Windowing/GPU/input | SDL3 | zlib | ✅ vendored (`extern/SDL`) |
| Shader cross-compile | SDL_shadercross | MIT-style | ✅ vendored |
| Math | cglm | MIT | ✅ vendored |
| Images | stb_image | Public domain | ✅ vendored |
| Shader compile (build) | glslangValidator | Khronos | ✅ wired in CMake |
| UDP plumbing under MTP | **SDL3_net** (decided 2026-12-21) — see A.8 | zlib | ✅ integrated: `extern/SDL_net`, Linux+MinGW builds verified |
| zstd (media/defs/blocks) | libzstd | BSD-2-Clause | ⬜ needed (step 7/8) |
| SRP bignum + SHA-256 | mbed TLS or libtomcrypt; port Luanti `srp.cpp` | Apache-2.0 / Unlicense / MIT | ⬜ needed (step 5) |
| Fonts | stb_truetype (same stb family) | Public domain | ⬜ needed (step 9.5) |
| Audio decoding | miniaudio or dr_libs | MIT/PD | ⬜ needed (step 12) |
| Optional Lua (full mod fidelity) | Lua 5.1 / LuaJIT | MIT-style | ⬜ optional (T3) |
| Protocol reference impl | miney (Python) | — | reference only |
| Profiling/fuzzing | RenderDoc, Tracy, libFuzzer/AFL++ | MIT/zlib-ish/Apache | tooling |

## README checklist mapping

| README.md item | Roadmap step |
|---|---|
| Setup | 1 |
| Read Docs | 1 |
| MTP reliability layer (UDP) | 1.5 |
| RX/TX hello handshake | 2 (+5, 6) |
| Rotate cube | 3 |
| Walk/place/break in premade world | 4 |
| SRP auth + negotiate protocol version | 5, 6 |
| Receive media | 7 |
| De-zstd blocks + parse def tables | 8 |
| Inventory packets + place&break nodes | 9 |
| Formspecs | 9.5 |
| Send movement to server | 11 |
| Chat | 12 |
| Fully compatible | 10, 13 |
| Optimize (PS3 / i3-12100+B570 targets) | 14 |
| Announcement + Discord/IRC/luanti server | 15 |
| Android/iOS/Web | 16 |

## Sources

Verified 2026-12-21 against:
- `luanti-org/luanti` master (Luanti 5.18.1, `LATEST_PROTOCOL_VERSION = 55`):
  `src/network/networkprotocol.h`, `src/network/networkpacket.cpp`, `src/util/serialize.h`,
  `src/util/srp.{h,cpp}`, `src/network/mtp/{internal.h,impl.cpp}`,
  `src/network/{server,client}packethandler.cpp`, `src/client/{client.cpp,content_cao.cpp}`,
  `src/constants.h`, `minetest.conf.example`, `doc/protocol.txt`.
- `libsdl-org/SDL` 3.4.x (GPU backends: Vulkan/Metal/D3D12/WebGPU; iOS support in CMake).
- `docs.luanti.org/for-engine-devs/network-protocol/`, `docs.luanti.org/about/irc/`,
  `docs.luanti.org/for-players/mobile/` (third-party-build warning),
  `luanti-org/luanti` issue #12649 (MultiCraft on the App Store).
- Algorithm references: Amanatides & Woo 1987
  (`cse.yorku.ca/~amana/research/grid.pdf`); Mikola Lysenko's meshing series (0fps.net, 2012);
  greedy meshing explainer (gedge.ca, 2014).

*Re-verify protocol details on every Luanti major release — opcodes and layouts are
version-gated and do drift.*

---

## Appendix A — Sending arbitrary bytes over UDP in C

*(Added 2026-12-22, same AI authorship as the rest of this file.)*

UDP is the transport Luanti uses, so this is the "hello world" underneath step 1.5.

### A.1 How UDP works

- **Datagrams, not streams.** Every `sendto()` is one independent message with preserved
  boundaries: the receiver gets exactly what you sent, or nothing. No delivery guarantee,
  no ordering, no retransmission — that's the application's job (for Luanti: that's MTP).
- **No connection handshake.** "Connecting" is a fiction: `connect()` on a UDP socket just
  sets the default destination so you can use `send()`/`recv()` instead of `sendto()`/`recvfrom()`.
  It also makes the OS deliver ICMP "port unreachable" errors back to you (`ECONNREFUSED`).
- **Size limits.** Keep datagrams ≤ ~1200 bytes to avoid IP fragmentation (Ethernet MTU 1500
  → ~1472 UDP payload; Luanti chunks at ~1400 minus headers — see MTP SPLIT). Fragmented
  UDP is fragile and often dropped by firewalls/NATs. Never rely on fragmentation.
- **IPv4/IPv6.** Use `getaddrinfo()` with `AF_UNSPEC` and try each result until one works
  (Luanti does the same — `UDPSocket::CreateEphemeral(ipv6)` picks the family).

**The datagram journey (what "sending bytes" actually means):**

```
   CFAVoxel (sender)                                Luanti server (receiver)
 +------------------------+                     +-------------------------+
 | sendto(s, buf, 1200)   | ── 1 UDP datagram ──> | recvfrom(...)            |
 +------------------------+   [UDP hdr][payload] +-------------------------+

   * one sendto() = exactly one message, boundaries preserved
   * it may arrive late, out of order, duplicated, or never
   * UDP itself promises: nothing beyond "here is one whole message"
```

| UDP gives you | UDP does NOT give you |
|---|---|
| message boundaries (no half-packets) | delivery (may drop) |
| per-packet independence | ordering (may reorder) |
| low overhead, no handshake | retransmission / congestion control |

### A.2 The moving parts

1. Create a socket: `socket(AF_INET/AF_INET6, SOCK_DGRAM, 0)` → a file descriptor (POSIX)
   or `SOCKET` (Windows Winsock).
2. Resolve the destination: `getaddrinfo(host, port, ...)`.
3. (Optional but recommended) `connect()` to set the default peer → ICMP errors, simpler code.
4. Send: `sendto(s, buf, len, 0, (struct sockaddr*)&addr, addrlen)` or `send()` if connected.
5. Receive: `recvfrom(s, buf, sizeof(buf), 0, (struct sockaddr*)&from, &fromlen)`.
6. Close: `close()` (POSIX) / `closesocket()` (Windows, after `WSAStartup`/`WSACleanup`).

### A.3 Minimal working pair (compilable on Linux and Windows/MinGW)

**`udp_server.c`** — echo server (this stands in for "a server somewhere else" while learning):

```c
// Build: cc udp_server.c -o udp_server        (Linux)
//        cc udp_server.c -o udp_server.exe -lws2_32   (MinGW)
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#pragma comment(lib, "ws2_32.lib")
typedef int sock_t;
#define SOCK_ERR SOCKET_ERROR
#else
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
typedef int sock_t;
#define SOCK_ERR (-1)
#endif

int main(int argc, char **argv) {
    int port = (argc > 1) ? atoi(argv[1]) : 4321;
#ifdef _WIN32
    WSADATA wsa; WSAStartup(MAKEWORD(2, 2), &wsa);
#endif
    sock_t s = socket(AF_INET, SOCK_DGRAM, 0);
    if (s == SOCK_ERR) { perror("socket"); return 1; }
    struct sockaddr_in addr; memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons((unsigned short)port);
    if (bind(s, (struct sockaddr *)&addr, sizeof(addr)) == SOCK_ERR) { perror("bind"); return 1; }
    printf("UDP echo server on port %d\n", port);
    for (;;) {
        char buf[1200];
        struct sockaddr_in from; memset(&from, 0, sizeof(from));
        int fromlen = sizeof(from);
        int n = recvfrom(s, buf, sizeof(buf), 0, (struct sockaddr *)&from, &fromlen);
        if (n < 0) { perror("recvfrom"); continue; }
        printf("got %d bytes from %s:%d\n", n, inet_ntoa(from.sin_addr), ntohs(from.sin_port));
        sendto(s, buf, n, 0, (struct sockaddr *)&from, fromlen); // echo it back
    }
}
```

**`udp_client.c`** — send arbitrary bytes (from a file or stdin) and print the echo:

```c
// Build: cc udp_client.c -o udp_client        (Linux)
//        cc udp_client.c -o udp_client.exe -lws2_32   (MinGW)
// Usage: ./udp_client host port [file|-]    (stdin if no file)
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#pragma comment(lib, "ws2_32.lib")
typedef int sock_t;
#define SOCK_ERR SOCKET_ERROR
#define CLOSESOCK closesocket
#else
#include <sys/socket.h>
#include <netdb.h>
#include <unistd.h>
typedef int sock_t;
#define SOCK_ERR (-1)
#define CLOSESOCK close
#endif

int main(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "usage: %s host port [file]\n", argv[0]); return 1; }
#ifdef _WIN32
    WSADATA wsa; WSAStartup(MAKEWORD(2, 2), &wsa);
#endif
    struct addrinfo hints, *res;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_UNSPEC;      // IPv4 or IPv6
    hints.ai_socktype = SOCK_DGRAM;
    if (getaddrinfo(argv[1], argv[2], &hints, &res) != 0) {
        fprintf(stderr, "cannot resolve %s:%s\n", argv[1], argv[2]); return 1;
    }
    sock_t s = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
    if (s == SOCK_ERR) { perror("socket"); return 1; }
    // connect() on UDP = set default destination. No packets are sent!
    if (connect(s, res->ai_addr, (int)res->ai_addrlen) == SOCK_ERR) { perror("connect"); return 1; }
    freeaddrinfo(res);

    FILE *in = (argc > 3 && strcmp(argv[3], "-")) ? fopen(argv[3], "rb") : stdin;
    static char buf[1200];            // stay under typical MTU
    int n = (int)fread(buf, 1, sizeof(buf), in);
    if (n <= 0) { fprintf(stderr, "no input\n"); return 1; }
    if (send(s, buf, n, 0) != n) { perror("send"); return 1; }
    printf("sent %d bytes to %s:%s\n", n, argv[1], argv[2]);

    char rbuf[65536];
    int r = recv(s, rbuf, sizeof(rbuf), 0);
    if (r > 0) printf("echoed back %d bytes\n", r);
    else perror("recv (no reply? firewall?)");
    CLOSESOCK(s);
    return r > 0 ? 0 : 1;
}
```

### A.4 Non-blocking pattern for a game loop

Never block the render frame on the network. Sketch (POSIX; on Windows use
`ioctlsocket(s, FIONBIO, &one)` and `WSAGetLastError() == WSAEWOULDBLOCK`):

```c
fcntl(s, F_SETFL, fcntl(s, F_GETFL, 0) | O_NONBLOCK);
struct pollfd pfd = { .fd = s, .events = POLLOUT | POLLIN };
int pr = poll(&pfd, 1, timeout_ms);        // timeout_ms = leftover frame time
if (pr > 0 && (pfd.revents & POLLOUT)) { /* drain your send queue with send() */ }
if (pr > 0 && (pfd.revents & POLLIN))  { /* recvfrom() in a loop until EAGAIN */ }
// -1 + errno EAGAIN/EWOULDBLOCK = "no data right now", NOT an error.
```

For CFAVoxel you won't do this by hand for Luanti traffic — MTP (step 1.5) sits on top and
owns the send queue, retransmits, and reassembly. But you'll write this plumbing once.

### A.5 Testing

- Local: run `udp_server`, then `./udp_client 127.0.0.1 4321 somefile.bin`.
- Quick raw test with netcat: `nc -u -l 4321` (receive side), `echo -n hi | nc -u HOST 4321`.
- Remote server: open the UDP port in the firewall (`ufw allow 4321/udp`, router port-forward
  if you're behind NAT — note **you** don't need a port-forward to *connect out*; outbound
  UDP works through NAT and replies find their way back to the same socket).
- Wireshark: filter `udp.port == 4321`; watch your datagrams leave and come back.
- NAT caveat: NAT tables expire idle UDP mappings (typically ~20–30 s). Gameplay traffic
  keeps it alive; for idle connections, send something (a ping) every ~10–15 s.

### A.6 Gotchas

- **No ordering, no delivery.** If you need both, you need MTP (or ENet/kcp) — don't hand-roll.
- **MTU black holes:** oversized datagrams get fragmented and silently dropped. Chunk at the
  application level (that's exactly what MTP SPLIT does).
- **ICMP errors on connected sockets:** a `send()` to an unreachable port can surface as
  `ECONNREFUSED`/`ENOBUFS` on a later call — handle it as "server gone".
- **Byte order:** ports need `htons()`/`htonl()`; payload convention is big-endian (same as
  Luanti — see Appendix B.4).
- **Windows:** `WSAStartup` once at init, `closesocket` not `close`, errors via
  `WSAGetLastError()` not `errno`.
- **Checksums:** the IPv4 UDP checksum is optional — it won't save you from application-level
  corruption concerns; add your own seqnums/lengths when the protocol demands it.

### A.7 Where this fits in CFAVoxel

Luanti's `src/network/socket.h` (`UDPSocket::Create` / `CreateEphemeral`) wraps exactly the
API above; MTP is the reliability layer built on it. Step 1.5 of this roadmap implements MTP
on this foundation.

### A.8 Could a library abstract the UDP layer? (added 2026-12-22)

**Layering reality first:** no library can abstract *MTP* — it's Luanti's private protocol and
the only implementations are Luanti's own C++ and miney (Python). Step 1.5 stays hand-written
regardless. A library can only replace the *socket plumbing* underneath it (this appendix).

Options, best fit first:

1. **SDL3_net** (zlib; separate submodule, same pattern as `extern/SDL`) — the "just enough"
sweet spot:
   - `NET_CreateDatagramSocket(addr_or_NULL, port, props)` (port 0 = ephemeral client),
     `NET_SendDatagram(sock, addr, port, buf, len)`, `NET_ReceiveDatagram(sock, &dgram)`.
   - `NET_ReceiveDatagram` **never blocks** (returns true with `*dgram == NULL` when empty) →
     just call it in a loop inside your `SDL_WaitEventTimeout` window; no fd/poll wiring.
   - Ports are host-order integers (no `htons`), `NET_Address` covers IPv4/IPv6, props for
     reuseaddr/broadcast.
   - Bonus for step 14: built-in `NET_SimulateDatagramPacketLoss` — test flaky-network behavior
     without `tc`/netem.
   - Caveats: one socket per thread (or serialize yourself); no send queue (MTP owns that);
     datagrams can arrive from any address — MTP's job to sort out who to trust.
2. **Hand-rolled thin module (~200–400 lines)** — what Luanti itself does (`src/network/socket.h`
   is a thin BSD/Winsock wrapper). The two programs in A.3 are the seed. Zero new dependencies,
   simplest static MinGW builds, maximum understanding. Since MTP is unavoidable work anyway,
   this is a perfectly legitimate choice.
3. **libuv** (MIT) — `uv_udp_t` plus a full event loop: mature, but brings its own loop/threading
   model to coexist with SDL3's. More than "just enough."

**Not for this project: ENet, kcp.** Those are *replacement protocols* (built-in reliability,
channels, fragmentation), not UDP abstractions. Luanti servers speak MTP over raw UDP — running
ENet underneath would double the reliability machinery and break wire compatibility. (ENet is
fine for *your own* protocol someday; kcp is the same family.)

**Recommendation:** SDL3_net if you want the least hand-written plumbing plus the packet-loss
simulator; hand-rolled if you want zero added dependencies and to see every byte. Either way,
MTP (step 1.5) is yours to write.

**Decision (2026-12-21): SDL3_net.** Integrated as `extern/SDL_net` (submodule, SDL3_net 3.3.0);
wired into CMakeLists (`BUILD_SHARED_LIBS OFF`, `SDLNET_SAMPLES OFF`, linked as
`SDL3_net::SDL3_net`); Linux Debug and MinGW Release builds both verified green. The built-in
`NET_SimulateDatagramPacketLoss` is available for step 14 testing. Reference implementations
ship with the module: `extern/SDL_net/examples/datagram.c` and `examples/echo-server.c`.

---

## Appendix B — How Luanti's networking works, end to end

*(Added 2026-12-21, same AI authorship. Authoritative sources: `src/network/networkprotocol.h`,
`src/network/mtp/`, `src/util/serialize.h`, `src/network/clientopcodes.cpp`,
`src/network/{server,client}packethandler.cpp`, `src/client/client.cpp` — all at luanti master,
protocol 55, verified 2026-12-21.)*

### B.1 The stack

```
+---------------------------------------------------------------------+
| Game logic: handshake, auth, media, world sync, movement, chat, ... |
+---------------------------------------------------------------------+
| Serialization: big-endian fields, strings/wstrings, version-gated   |
| layouts, fixed-point movement blob          (networkprotocol.h)     |
+---------------------------------------------------------------------+
| MTP: channels 0/1/2; RELIABLE (ACK+retransmit+ordering),            |
| ORIGINAL (fire-and-forget), SPLIT (fragmentation),                   |
| CONTROL (peer-id, ACK, PING, DISCO)             (src/network/mtp/)  |
+---------------------------------------------------------------------+
| UDP datagrams (no delivery/order guarantees) — default port 30000   |
+---------------------------------------------------------------------+
| IP / IPv4 / IPv6                                                     |
+---------------------------------------------------------------------+
```

Key point: **UDP gives you nothing** (no delivery, no order, no bounds). MTP adds exactly
what the game needs: reliable ordered channels for state, fire-and-forget for high-frequency
updates, fragmentation for big payloads, and RTT/loss measurement. Luanti never uses TCP.

### B.2 Connection lifecycle (compact overview)

```
client                                            server (UDP 30000)
  │── phase 1: MTP bootstrap (get a peer id) ────── │   detail: C.1
  │── TOSERVER_INIT 0x02 (unreliable, retry 1.5s) >│
  │ <───────────────────────── TOCLIENT_HELLO ──── │   carries auth_mechs bitmask
  │── phase 2: auth (FIRST_SRP / SRP / legacy) ───> │   detail: C.2
  │ <─────────────────────── TOCLIENT_AUTH_ACCEPT ─ │   map seed + send interval
  │── TOSERVER_INIT2 0x11 ──────────────────────── >│   data flow unlocked
  │ <── ITEMDEF → NODEDEF → ANNOUNCE_MEDIA ──────── │   detail: C.3
  │       → MOVEMENT → TIME_OF_DAY → CSM flags     │
  │── (fetch missing media, then) ──────────────── >│
  │── TOSERVER_CLIENT_READY 0x43 ───────────────── >│
  │ <── PLAYER_LIST → BLOCKDATA × N ─────────────── │   the world arrives
  │══ phase 4: steady state ══════════════════════════  detail: C.4
  │    PLAYERPOS ↕ (yours) / edits, entity messages,
  │    chat, sounds, time, HUD … (theirs)           │
```

The full ordered flow with every packet's contents is **Appendix C**. The server only starts
streaming the world after `CLIENT_READY` (which triggers `StageTwoClientInit` + player-list
send — `serverpackethandler.cpp`).

### B.3 MTP internals (verified constants)

**Base header (7 bytes, all big-endian):** `u32 protocol_id = 0x4F457403`, `u16 sender_peer_id`,
`u8 channel`.

```
MTP base header — 7 bytes, big-endian
┌────────────────────────────┬────────────────┬─────────┐
│ protocol_id (u32)          │ sender_peer_id │ channel │
│ bytes on wire:             │ (u16)          │ (u8)    │
│ 4F 45 74 03                │ 00 00 = "new"  │ 0..2    │
└────────────────────────────┴────────────────┴─────────┘
  0   1   2   3              4   5             6

Each type then adds its own header on top of this base:
  CONTROL   + [u8 type=0][u8 controltype]           (ACK/SET_PEER_ID/PING/DISCO)
  ORIGINAL  + [u8 type=1]                           (fire-and-forget)
  SPLIT     + [u8 type=2][u16 seq][u16 chunks][u16 chunk#]
  RELIABLE  + [u8 type=3][u16 seq]                  (ACK-forced, ordered)
```

**Packet types:**

| Type | Value | Header | Semantics |
|---|---|---|---|
| CONTROL | 0 | u8 type, u8 controltype | ACK(u16 seqnum), SET_PEER_ID(u16), PING, DISCO |
| ORIGINAL | 1 | u8 type | fire-and-forget, no overhead beyond 1 byte |
| SPLIT | 2 | u8, u16 seqnum, u16 chunk_count, u16 chunk_num | fragmentation; reassembly buffer, dropped on timeout |
| RELIABLE | 3 | u8, u16 seqnum | ACK-forced delivery, in-order; payload recursively processed |

**Reliability algorithm:** per-channel u16 seqnum starting at 65500 (max 65535); RELIABLE
packets buffered until ACKed; retransmit timers with exponential backoff — min 0.1 s, max
2.0 s, factor 2, scale base 1.5 (`mtp/impl.cpp`); received RELIABLE packets queued for
in-order delivery; `CONTROLTYPE_PING` every 5 s measures RTT. MTP also tracks min/max/avg RTT,
jitter, and loss rate (`rtt_stat_type`/`rate_stat_type` in `connection.h`) — surface these in
CFAVoxel's debug UI.

**Channels — actual usage (verified in `clientopcodes.cpp`, `serverCommandFactoryTable`):**

| Channel | Used for | Packets (name, reliable?) |
|---|---|---|
| 1 | connection/media lifecycle | INIT (0x02, **unreliable** — retry at app level), INIT2 (0x11, R), REQUEST_MEDIA (0x40, R), CLIENT_READY (0x43, R) |
| 0 | gameplay | MODCHANNEL_JOIN/LEAVE/MSG (0x17–19, R), PLAYERPOS (0x23, **unreliable**), INVENTORY_ACTION (0x31, R), CHAT_MESSAGE (0x32, R), DAMAGE (0x35, R), PLAYERITEM (0x37, R), RESPAWN_LEGACY (0x38, R), INTERACT (0x39, R), NODEMETA_FIELDS (0x3b, R), INVENTORY_FIELDS (0x3c, R) |
| 2 | bulk/data acks | GOTBLOCKS (0x24, R), DELETEDBLOCKS (0x25, R), REMOVED_SOUNDS (0x3a, R), HAVE_MEDIA (0x41, R) |

**Peer lifecycle:** peer 0 = "I'm new" → server assigns an id via SET_PEER_ID → you use it for
everything → DISCO on quit. Server is always peer 1.

### B.4 Serialization primer

- **Luanti packet framing:** `[u16 BE command][fields…]` — the command is u16 on the wire
  (not u8); the datagram is the length boundary (no length prefix). The dummy first-contact
  packet (command 0) serializes to **zero bytes** (`oldForgePacket`, `networkpacket.cpp:510`).
- **Everything is big-endian** (`serialize.h`: `htobe16/32/64`). No exceptions.
- Types: `u8/u16/u32/u64`, `i16/i32`, `f32` (all BE); `bool` = u8; `v2f/v3f` = N×f32;
  `v2s16/v3s16` = N×i16.
- `string` = u16 BE length + bytes. `wstring` = u16 BE length (code units) + UTF-16 code units
  with surrogate-pair handling (`networkpacket.cpp:133-199`) → convert to UTF-8 internally.
- Raw blobs (serialized def tables, mapblocks, PointedThing, inventory lists) = u32 BE length +
  bytes; often **zstd-compressed** (defs, media, mapblocks).
- **Version gates:** layouts depend on the negotiated protocol version — e.g. `v2x = v2f if
  proto ≥ 46 else v2s16` (netproto.h:562), optional trailing fields (CLIENT_READY formspec_ver).
  Build table-driven parsers (step 6), not `#if` ladders.
- **Fixed-point conventions** (PLAYERPOS/INTERACT movement blob, built by `writePlayerPos`,
  `client.cpp:1098-1130`): pos×100, speed×100, pitch×100, yaw×100 as s32; keyPressed u32 bitmask;
  **fov = u8 min(255, fov_radians×80)** (`client.cpp:1101`); wanted_range = u8 ceil(blocks/16);
  camera-inverted flag; then f32 movement_speed + movement_direction. The whole blob is appended
  via `putRawString` (u32 BE len + bytes) and cached — only re-send when it changes.

### B.5 Packet reference by phase (study aid; truth = `networkprotocol.h`)

**Connection:** TOSERVER_INIT 0x02 → TOCLIENT_HELLO 0x02 → auth → TOCLIENT_AUTH_ACCEPT 0x03 →
TOSERVER_INIT2 0x11. Denials: TOCLIENT_ACCESS_DENIED 0x0A (u8 reason + string + reconnect bool),
_LEGACY 0x35 (wstring). Sudo mode: ACCEPT/DENY 0x04/0x05.

**Auth mechanisms (bitmask in HELLO):** FIRST_SRP (new acct / password change), SRP (existing,
new-format `salt#1#verifier#...`), LEGACY_PASSWORD (old base64). Packets: FIRST_SRP 0x50,
SRP_BYTES_A 0x51, SRP_BYTES_S_B 0x60, SRP_BYTES_M 0x52.

**Content:** NODEDEF 0x3a, ITEMDEF 0x3d — u32 len + zstd-compressed serialized def managers.

**Media:** ANNOUNCE_MEDIA 0x3c (name array + sha1 digests + optional URL), MEDIA 0x38 (zstd
bunches), MEDIA_PUSH 0x2c (per-file push w/ token); client replies HAVE_MEDIA 0x41, then
CLIENT_READY 0x43. REQUEST_MEDIA 0x40.

**World:** BLOCKDATA 0x20 (v3s16 + serialized mapblock, zstd per server config), ADDNODE 0x21
(+keep_metadata), REMOVENODE 0x22, NODEMETA_CHANGED 0x59; acks GOTBLOCKS 0x24 / DELETEDBLOCKS 0x25.

**Player:** PLAYERPOS 0x23 (unreliable), MOVE_PLAYER 0x34 (plain f32s), MOVE_PLAYER_REL 0x5d
(relative v3f), PLAYER_SPEED 0x2b (v3f added_vel), HP 0x33, BREATH 0x4e, FOV 0x36, EYE_OFFSET
0x52, LOCAL_PLAYER_ANIMATIONS 0x51, CAMERA 0x48, UPDATE_PLAYER_LIST 0x56 (nametags).

**Interaction/inventory:** INTERACT 0x39 (the only path for place/break/use — server validates
and echoes ADDNODE/REMOVENODE), PLAYERITEM 0x37 (wield), INVENTORY 0x27 (serialized list blob),
INVENTORY_ACTION 0x31 (moves), NODEMETA_FIELDS 0x3b / INVENTORY_FIELDS 0x3c (formspec events as
key/value field maps).

**Entities:** ACTIVE_OBJECT_REMOVE_ADD 0x31 (spawn/despawn + init blobs), ACTIVE_OBJECT_MESSAGES
0x32 (per-object state/position blobs; no dedicated position packet exists).

**Chat/world state:** CHAT_MESSAGE 0x2f (u8 ver/type, wstrings, u64 ts) / TOSERVER_CHAT 0x32;
TIME_OF_DAY 0x29, SET_SKY 0x4f, SET_SUN/MOON/STARS 0x5a–0x5c, CLOUD_PARAMS 0x54, SET_LIGHTING
0x63; PRIVILEGES 0x41; PLAY_SOUND 0x3f / STOP_SOUND 0x40; particles 0x46/0x47/0x53/0x64; HUD
0x49–0x4d; formspecs SHOW 0x44 / PREPEND 0x61 / INVENTORY_FORMSPEC 0x42 / DETACHED 0x43;
mod channels 0x17–0x19 (client→server) and 0x57–0x58 (server→client).

### B.6 Client state machine (verified in `clientopcodes.cpp`)

The official client gates packets by connection state: `TOCLIENT_STATE_NOT_CONNECTED` accepts
only HELLO / AUTH_ACCEPT / ACCESS_DENIED(_LEGACY); `TOCLIENT_STATE_CONNECTED` accepts the rest.
CFAVoxel should mirror this: drop anything unexpected for the current state instead of parsing
it (defense against version skew and malformed input).

### B.7 Failure modes and recovery

- **Denial codes** (map to UI): WRONG_PASSWORD, WRONG_VERSION, WRONG_NAME, WRONG_CHARS_IN_NAME,
  EMPTY_PASSWORD, TOO_MANY_USERS, ALREADY_CONNECTED, UNEXPECTED_DATA, SERVER_FAIL…
- **Lost INIT:** it's unreliable — retry on timeout until HELLO arrives.
- **Server restart / vanishing:** MTP stops ACKing → resend timers expire → treat as disconnected;
  honor the ACCESS_DENIED `reconnect` flag; reconnect with backoff.
- **NAT:** outbound UDP traverses NAT fine; replies return to the same socket. Keep NAT bindings
  alive with the 5 s PING (gameplay traffic does this anyway while playing).
- **MTU:** never emit datagrams near 1500 B; let MTP SPLIT handle big payloads (defs, media).
- **Hostile/malformed packets:** your parser is internet-facing — bounds-check every length
  field, fail closed, log and drop (step 14 fuzzing).

### B.8 Mapping to this roadmap

| Appendix B section | Roadmap step |
|---|---|
| B.3 MTP internals | 1.5 |
| B.2 handshake + B.6 state machine | 2, 6 |
| B.3 auth + B.5 auth packets | 5 |
| B.4 serialization | 6 |
| B.5 media/content/world | 7, 8, 9 |
| B.5 interaction/entities/player/chat | 9.5, 10, 11, 12 |
| B.7 failure modes | 13, 14 |
| B.9 packet anatomy | 1.5, 6 |

### B.9 Packet anatomy — one datagram, layer by layer (added 2026-12-23)

Verified against master **and the 5.18.1 tag** (framing identical): `mtp/impl.cpp`
(`makePacket`/`makeOriginalPacket`/`makeSplitPacket`/`makeReliablePacket`/
`processReliableSendCommand`), `mtp/threads.cpp` (receive router + `IncomingSplitBuffer`),
`networkpacket.cpp` (`oldForgePacket`/`putRawPacket`).

```
[ IP header │ UDP header ]                          OS network layer (~28 B;
                                                     port 30000, UDP only)
┌───────────────────────────────────────────────────────────────────────┐
│ LAYER 1 — MTP base header (7 B, BE)                                   │
│  protocol_id u32 = 4F 45 74 03 │ sender_peer_id u16 │ channel u8      │
│  (wrong magic → datagram dropped, threads.cpp:944)                    │
├───────────────────────────────────────────────────────────────────────┤
│ LAYER 2 — MTP type header (1–7 B)                                     │
│  CONTROL  (0): +u8 controltype  → ACK:+u16 seq · SET_PEER_ID:+u16     │
│                                  id · PING/DISCO: no payload          │
│  ORIGINAL (1): nothing                                                │
│  SPLIT    (2): +u16 seq · u16 chunk_count · u16 chunk_num             │
│  RELIABLE (3): +u16 seqnum                                            │
│    └─ payload RECURSES: contains ORIGINAL or SPLIT — a nested         │
│       RELIABLE is rejected ("Found nested reliable packets")          │
├───────────────────────────────────────────────────────────────────────┤
│ LAYER 3 — RELIABLE/SPLIT composition (sender side)                    │
│  chunksize_max = max_packet_size − 7 (base) − 3 (reliable)            │
│  small: [RELIABLE][ORIGINAL][payload]                                 │
│  large: payload → SPLIT chunks; each chunk gets its own               │
│         RELIABLE wrapper (own seqnum + ACK); receiver reassembles     │
│         in IncomingSplitBuffer keyed by the split seqnum              │
├───────────────────────────────────────────────────────────────────────┤
│ LAYER 4 — Luanti packet (NetworkPacket)                               │
│  command u16 BE   ← opcode; TOSERVER_INIT (0x02) = bytes 00 02        │
│  fields…          ← version-gated by negotiated protocol version,     │
│                     all BE, command-specific (see B.4)                │
└───────────────────────────────────────────────────────────────────────┘
```

#### B.9.1 A complete packet, byte for byte — TOCLIENT_HELLO (24 payload bytes)

One real datagram, every byte accounted for. The OS prepends a 20-byte IPv4 header and an
8-byte UDP header (not part of the Luanti packet); the table below is the datagram payload.

```
 off  size  example value      layer  meaning
 ───  ────  ───────────────    ─────  ─────────────────────────────────────────────
  0    4     4F 45 74 03         1    protocol_id (u32 BE magic)
  4    2     00 01               1    sender_peer_id = 1 (server)
  6    1     00                  1    channel = 0
  7    1     03                  2    MTP type = RELIABLE
  8    2     FF 5D               2    RELIABLE seqnum (u16 BE; here 65501 — SET_PEER_ID
                                        consumed 65500 on this channel; starts at 65500)
 10    1     01                  3    inner type = ORIGINAL (RELIABLE's payload)
 11    2     00 02               4    command = TOCLIENT_HELLO (u16 BE)
 13    1     <srv value>         4    deployed serialization version (u8; same byte in
                                        every packet this server sends)
 14    2     00 00               4    unused u16 (was "network compression", never done)
 16    2     00 37               4    deployed protocol version = 55 (u16 BE)
 18    4     00 00 00 07         4    auth_mechs bitmask (u32 BE; 0x07 = all three
                                        mechanisms offered: LEGACY|SRP|FIRST_SRP)
 22    2     00 00               4    unused string (u16 length 0)
 ───  ────  ───────────────
 total payload = 24 bytes;  + 8 UDP + 20 IP = 52 bytes on the wire
```

#### B.9.2 Layer 2 byte-by-byte — all four MTP types

The type byte is the FIRST byte after the 7-byte base header; everything after it belongs
to that type.

```
CONTROL (type 0) — protocol housekeeping, sent raw (no ORIGINAL wrapper):
  byte 0    = 00                type
  byte 1    = controltype       00=ACK  01=SET_PEER_ID  02=PING  03=DISCO
  bytes 2-3 = u16 seqnum        (ACK: the RELIABLE seqnum being acknowledged)
  bytes 2-3 = u16 peer id       (SET_PEER_ID: the id you were assigned)
  — none                       (PING / DISCO carry no payload)

ORIGINAL (type 1) — fire-and-forget:
  byte 0    = 01                type
  byte 1..  = payload           the Luanti packet (layer 4) starts HERE — nothing else

SPLIT (type 2) — one fragment of a bigger message:
  byte 0    = 02                type
  bytes 1-2 = u16 split seqnum  identifies WHICH message this chunk belongs to
  bytes 3-4 = u16 chunk_count   total chunks for this message
  bytes 5-6 = u16 chunk_num     this chunk's index (0-based)
  byte 7..  = data slice        payload of THIS fragment

RELIABLE (type 3) — forced delivery, ordered:
  byte 0    = 03                type
  bytes 1-2 = u16 seqnum        per-channel, starts 65500, +1 per reliable send;
                                  the receiver ACKs this value, retransmits until acked
  byte 3..  = payload           RECURSES: contains an ORIGINAL or a SPLIT
                                  (a nested RELIABLE is rejected)
```

#### B.9.3 Layer 3 — composition rules, byte-level

```
SMALL reliable packet (fits one datagram):
  [BASE 7][RELIABLE: 03 seq16][ORIGINAL: 01][Luanti packet…]
   7 B      3 B                  1 B          from byte 11
  Receiver: strip 7+3+1 → layer 4. One ACK for this seqnum.

LARGE reliable packet (NODEDEF, big BLOCKDATA…):
  per datagram: [BASE 7][RELIABLE: 03 seq16][SPLIT: 02 splitseq16 count16 num16][slice]
   slice size ≤ chunksize_max − 7, where chunksize_max = max_packet_size − 10
  Each datagram has its OWN RELIABLE seqnum + its own ACK. Chunks may arrive in any
  order, interleaved with other split messages. Reassembled in IncomingSplitBuffer
  (keyed by splitseq16) → reassembled bytes = the Luanti packet directly (no ORIGINAL
  wrapper after reassembly).

UNRELIABLE packet (PLAYERPOS, INIT…):
  small: [BASE 7][ORIGINAL: 01][Luanti packet…]        (chunksize_max = max − 7)
  large: [BASE 7][SPLIT: 02 …][slice] × N              (no RELIABLE, no ACK — may drop)
```

#### B.9.4 Layer 4 byte-by-byte — command + field primitives

```
bytes 0-1   = u16 BE command (opcode). TOSERVER_INIT (0x02) → 00 02.
              Command 0 = the dummy packet (serializes to nothing at all).
byte 2..    = fields, in the order networkprotocol.h lists them for that opcode,
              GATED by the negotiated protocol version (a field marked
              "if proto >= 48" simply does not exist on older connections).
```

| Primitive | Wire size (all big-endian) |
|---|---|
| `u8` / `i8` / `bool` | 1 |
| `u16` / `i16` | 2 |
| `u32` / `i32` | 4 |
| `u64` / `i64` | 8 |
| `f32` | 4 (IEEE-754, big-endian "network order" — `operator<</>>(float)` = `writeF32/readF32`) |
| `v2f` / `v3f` / `v4f` | N × 4 |
| `v2s16` / `v3s16` | N × 2 |
| `string` | u16 length + that many bytes (≤ 65535) |
| `wstring` | u16 length (code units) + UTF-16 BE code units × 2 (surrogate pairs; ≤ 65535) |
| long/raw string (`putLongString`/`putRawString`) | u32 length + bytes (≤ 64 MB) |
| zstd blob (defs, media, mapblock payloads) | u32 length + compressed bytes |

**The movement blob** (PLAYERPOS 0x23 payload; also the tail of INTERACT 0x39) — exactly
47 bytes (`writePlayerPos`, `client.cpp:1095-1130`), wrapped in `putRawString`
(`[u32 len = 47][47 bytes]`):

```
 off  size  field
  ─   ───   ─────────────────────────────────────────────────────────
  0    12    v3s32 position × 100     (X, Y, Z; node coords × 100, s32 BE)
 12    12    v3s32 speed × 100
 24     4    s32 pitch × 100
 28     4    s32 yaw × 100
 32     4    u32 keyPressed (bitmask)
 36     1    u8 fov = min(255, fov_radians × 80)
 37     1    u8 wanted_range = min(255, ceil(wanted_range / 16))
 38     1    u8 camera_inverted
 39     4    f32 movement_speed
 43     4    f32 movement_direction
      ───
      47 total
```

**Auth bitmask values** (`networkprotocol.h:931-943`): `LEGACY_PASSWORD = 1<<0 = 0x01`,
`SRP = 1<<1 = 0x02`, `FIRST_SRP = 1<<2 = 0x04` — a default server offers `0x00000007`.

**Worked example 1 — first contact (the dummy packet).** Command 0 serializes to an
empty buffer, so there is no layer 4 at all:

```
[4F 45 74 03] [00 00]   [00]  [03] [FF 5C]  [01]
  magic        peer=0    ch0   REL   seq=     ORI
             ("new")        65500       (empty payload)
= 11 bytes + IP/UDP.  Server: createPeer() → CONTROL{SET_PEER_ID N}.
```

**Worked example 2 — TOSERVER_INIT** (small, *unreliable*, channel 1;
`sendInit`, `client.cpp:1214-1223`):

```
[4F 45 74 03] [peer u16] [01]  [01]        base (ch1) + ORIGINAL
[00 02]                                 command: TOSERVER_INIT (u16 BE)
[ser_ver u8] [00 00 unused] [min_proto u16=37] [max_proto u16=55]
[u16 len] [name bytes]                   player name
Overhead: 7 + 1 + 2 = 10 B (+ IP/UDP)
```

**Worked example 3 — TOCLIENT_NODEDEF** (large, *reliable*, channel 0).
Reassembles to `[00 3a][u32 len][zstd(ItemDefManager)…]`; on the wire it is N datagrams:

```
[4F 45 74 03] [peer] [00]  [03] [seq]      base (ch0) + RELIABLE (per-chunk seq, ACKed)
[02] [split_seq u16] [chunk_count u16] [chunk_num u16]   SPLIT
[data slice ≤ chunksize_max]                            …
```

**Header overhead** (excluding IP/UDP):

| Packet kind | Overhead |
|---|---|
| CONTROL PING / DISCO | 9 B |
| CONTROL ACK / SET_PEER_ID | 11 B |
| unreliable (ORIGINAL) | 10 B + command u16 |
| reliable, small | 13 B + command u16 |
| reliable, split chunk | 17 B per chunk (command rides the reassembled message) |

**Gotchas for a hand-written parser (step 1.5/6):**

1. The command is **u16 BE** — opcodes fit in u8 but the wire field is 2 bytes.
2. RELIABLE **nests** ORIGINAL/SPLIT inside — recurse on the type byte, and reject a
   nested RELIABLE (Luanti does).
3. SPLIT chunks are ACKed individually at the RELIABLE layer; reassembly is a separate
   buffer keyed by the *split* seqnum. Chunks may arrive out of order / interleaved
   between different split messages.
4. Channel is per-datagram — one logical message never spans channels.
5. Version-gating lives **only in layer 4** (field layouts). Layers 1–3 are
   version-independent.
6. Blob fields are `u32 BE length + zstd bytes` — decompress *after* bounds-checking
   the length (fail closed; the parser is internet-facing).

---

## Appendix C — Session packet flow: what arrives, in what order, with contents

*(Added 2026-12-22, same AI authorship. Verified against luanti master: `mtp/threads.cpp`,
`client.cpp`, `clientpackethandler.cpp`, `clientmedia.cpp`, `serverpackethandler.cpp`. Field
layouts per `networkprotocol.h`; opcodes drift between Luanti releases — re-verify.)*

### C.0 The four phases

```
 Phase 1            Phase 2              Phase 3                  Phase 4
 MTP bootstrap  →   Handshake + auth →   Content sync         →   Steady state
 (get a peer id)    (INIT/HELLO/SRP/     (defs → media →          (gameplay:
                     INIT2)               READY → blocks)          movement, edits,
                                                                    entities, chat,
                                                                    sounds, time)
```

Everything below follows this order. "You" = CFAVoxel; "server" = a Luanti server.

### C.1 Phase 1 — MTP bootstrap (before any Luanti packet)

```
You                                               Luanti server
 │                                                 │
 │  [1] RELIABLE, channel 0, sender_peer_id = 0    │
 │      EMPTY dummy packet                         │
 │      (mtp/threads.cpp:526-529 — its only job:   │
 │       "I'm new, assign me an id")               │
 │ ──────────────────────────────────────────────> │  unknown sender!
 │                                                 │  (rate-limited)
 │                                                 │  createPeer(): random id N
 │                                                 │  (not 0, not 1; impl.cpp:1580)
 │  [2] CONTROL { SET_PEER_ID = N }                │
 │ <────────────────────────────────────────────── │
 │                                                 │
 │  [3] from now on: sender_peer_id = N on         │
 │      every packet; RELIABLE packets get ACKed   │
```

- If [2] gets lost: your later packets still arrive; the server recognizes you by sender
  address and manually re-sends the SET_PEER_ID reply (`threads.cpp:967-974`).
- Peer id legend: **0** = "I'm new", **1** = server, anything else = assigned to you.
- Until [3] completes, `Connected()` is false (`mtp/impl.cpp:1443`).

### C.2 Phase 2 — Handshake + auth

```
You                                               Luanti server
 │  [4] TOSERVER_INIT 0x02 (ch1, UNRELIABLE)       │
 │      { ser_ver, min_proto=37, max_proto, name } │
 │      re-sent every 1.5 s until answered         │
 │      (client.cpp:456-467) ────────────────────> │
 │                                                 │
 │  [5] TOCLIENT_HELLO 0x02                        │
 │      { deployed ser_ver, unused u16,            │
 │        deployed proto_ver, auth_mechs bitmask,  │
 │        unused string }                          │
 │ <────────────────────────────────────────────── │
 │                                                 │
 │   choose a branch from the auth_mechs bitmask:  │
 │                                                 │
 │  [6a] FIRST_SRP (new account / empty password): │
 │      TOSERVER_FIRST_SRP 0x50                    │
 │      { salt, verifier, is_empty } ────────────> │  stored + accepted.
 │                                                 │  NO proof step.
 │                                                 │  (disallow_empty_password
 │                                                 │   → EMPTY_PASSWORD denial)
 │                                                 │
 │  [6b] SRP (existing account with a password):   │
 │      TOSERVER_SRP_BYTES_A 0x51                  │
 │      { A, current_login_based_on } ───────────> │
 │ <───────── TOCLIENT_SRP_BYTES_S_B 0x60 {S,B} ── │
 │      TOSERVER_SRP_BYTES_M 0x52 { M } ─────────> │  session verified;
 │                                                 │  wrong pw → denial
 │  [6c] LEGACY_PASSWORD: old base64-hash accounts │  (rare; defer)
 │                                                 │
 │  [7] on success:                                │
 │ <───────── TOCLIENT_AUTH_ACCEPT 0x03            │
 │      { unused v3f, MAP SEED u64,                │
 │        RECOMMENDED SEND INTERVAL f32,           │
 │        sudo auth methods u32 }                  │
 │      on failure instead:                        │
 │ <───────── TOCLIENT_ACCESS_DENIED 0x0A          │
 │      { reason u8, custom string, reconnect bool }│
 │                                                 │
 │  [8] TOSERVER_INIT2 0x11 (ch1, RELIABLE)        │
 │      + optional language string ──────────────> │  DATA FLOW UNLOCKED
```

### C.3 Phase 3 — Content sync (exact server order)

After INIT2, `handleCommand_Init2` sends, **in this order**
(`serverpackethandler.cpp:280-320`):

```
  1. TOCLIENT_ITEMDEF   0x3d   u32 len + zstd(ItemDefManager)
  2. TOCLIENT_NODEDEF   0x3a   u32 len + zstd(NodeDefManager)
  3. TOCLIENT_ANNOUNCE_MEDIA 0x3c
       proto >= 48: u32 len + zstd(name array) + raw sha1[20] per file
                    + comma-separated remote media server URLs
       proto <  48: u16 count + (name, base64-sha1) pairs
  4. TOCLIENT_MOVEMENT  0x45   12 × f32 physics constants
  5. TOCLIENT_TIME_OF_DAY 0x29 u16 time (0–23999) + f32 time_speed
  6. TOCLIENT_CSM_RESTRICTION_FLAGS 0x2a  u32 flags
```

Then the media dance (client side, `ClientMediaDownloader`):

```
  7. for each announced file: check LOCAL CACHE by sha1
       missing → fetch from remote media servers (from step 3), or
       TOSERVER_REQUEST_MEDIA 0x40 → server answers
       TOCLIENT_MEDIA 0x38 bunches:
         { u16 num_bunches, u16 bunch_i, u32 num_files,
           per file: u16 name len + name + u32 len + zstd data }
  8. all content received + node visuals built + mesh thread started
     → Client::afterContentReceived (client.cpp:1935)
     → TOSERVER_CLIENT_READY 0x43
       { major, minor, patch, u8 0, u16 len + version string,
         u16 FORMSPEC_API_VERSION }
```

Server after CLIENT_READY (`handleCommand_ClientReady`):

```
  9.  TOCLIENT_UPDATE_PLAYER_LIST 0x56
       { u8 PLAYER_LIST_INIT, u16 count, names... }   (nametags)
  10. world streaming begins:
       TOCLIENT_BLOCKDATA 0x20 × N
         { v3s16 pos + serialized mapblock (zstd per server config) }
       you ack each area: TOSERVER_GOTBLOCKS 0x24 / DELETEDBLOCKS 0x25 (ch2)
       more BLOCKDATA keeps arriving as you move
```

**Dynamic media** (mods adding textures at runtime) is a separate loop:

```
  server → TOCLIENT_MEDIA_PUSH 0x2c { sha1[20], filename, cached, u32 token }
             (proto >= 40; the file is fetched separately, not inline)
  you    → fetch/load the file, verify sha1
  you    → TOSERVER_HAVE_MEDIA 0x41 { u8 count (<=255 per packet), u32 tokens... }
  server → fires on_dynamic_media_added(token, player)
```

### C.4 Phase 4 — Steady state: what arrives, when

**You receive** (trigger → contents):

| Packet | When | Contents (summary) |
|---|---|---|
| ACTIVE_OBJECT_MESSAGES 0x32 | ~per entity update | per object: u16 id + u16 len + state blob (position etc.) |
| MOVE_PLAYER 0x34 | server corrections | v3f pos + f32 pitch/yaw (plain floats) |
| ADDNODE 0x21 / REMOVENODE 0x22 | world edits (yours/others) | v3s16 pos (+ keep_metadata for add) |
| BLOCKDATA 0x20 | while moving/exploring | v3s16 + mapblock blob; ack with GOTBLOCKS/DELETEDBLOCKS |
| CHAT_MESSAGE 0x2f | chat | u8 ver/type, wstrings, u64 timestamp |
| TIME_OF_DAY 0x29 | join + on changes | u16 time + f32 speed (you advance locally between) |
| HP 0x33 / BREATH 0x4e | on change | u16 |
| PLAY_SOUND 0x3f / STOP_SOUND 0x40 | sounds | name, gain, type, pos, object_id, loop, fade, pitch… |
| UPDATE_PLAYER_LIST 0x56 | join/leave | list-init flag + names |
| INVENTORY 0x27 | inventory changes | serialized inventory-list blob |
| SHOW_FORMSPEC 0x44 / PREPEND 0x61 / INVENTORY_FORMSPEC 0x42 | GUIs | formspec string + formname |
| NODEMETA_CHANGED 0x59 | metadata | pos + changes |
| PRIVILEGES 0x41 | join/change | u16 count + names |
| SET_SKY 0x4f / SET_SUN/MOON/STARS 0x5a-c / CLOUD_PARAMS 0x54 / SET_LIGHTING 0x63 | sky changes | texture/colour params |
| FOV 0x36 / EYE_OFFSET 0x52 / LOCAL_PLAYER_ANIMATIONS 0x51 / CAMERA 0x48 | occasional | misc player/visual state |
| SPAWN_PARTICLE(BATCH) 0x46/0x64 / ADD_PARTICLESPAWNER 0x47 | effects | particle params |
| MODCHANNEL_MSG/SIGNAL 0x57/0x58 | mod traffic | channel + payload (tolerate/ignore initially) |

**You send** (channel/reliability from `clientopcodes.cpp`):

| Packet | Ch / Reliability | When |
|---|---|---|
| PLAYERPOS 0x23 | 0 / **UNRELIABLE** | at recommended send interval, only when changed & alive |
| INTERACT 0x39 | 0 / reliable | every punch/dig/place/use (carries PointedThing + movement blob) |
| PLAYERITEM 0x37 | 0 / reliable | wield change |
| INVENTORY_ACTION 0x31 | 0 / reliable | inventory moves |
| CHAT_MESSAGE 0x32 | 0 / reliable | chat |
| NODEMETA_FIELDS 0x3b / INVENTORY_FIELDS 0x3c | 0 / reliable | formspec events (key/value maps) |
| DAMAGE 0x35 / MODCHANNEL_* 0x17-19 | 0 / reliable | as needed |
| GOTBLOCKS 0x24 / DELETEDBLOCKS 0x25 / REMOVED_SOUNDS 0x3a / HAVE_MEDIA 0x41 | 2 / reliable | acks |
| REQUEST_MEDIA 0x40 | 1 / reliable | missing announced media |
| MTP CONTROL PING | — | every 5 s, both directions (RTT) |

### C.5 Debugging mental model

- **Where am I?** No peer id yet → phase 1. No HELLO → phase 1/2 (check the dummy packet +
  SET_PEER_ID in Wireshark). Blank world after join → phase 3 (defs/media not applied).
  Entities not moving → phase 4 blob parsing.
- **Symptom → likely cause:** no HELLO despite sending INIT → peer assignment failed (check
  your sender_peer_id stays 0 until SET_PEER_ID). AUTH_ACCEPT never comes → auth branch wrong
  (read the HELLO bitmask; don't assume). World invisible → CLIENT_READY sent too early
  (before media/def processing finished).
- **Tools:** Wireshark (`udp.port == 30000`, look for the `4F 45 74 03` magic),
  `NET_SimulateDatagramPacketLoss` for loss testing, official client side-by-side as oracle.

---

## Appendix D — Session packet trace (byte-level, in order)

*(Added 2026-12-22, same AI authorship. Every field below verified against luanti master
AND the 5.18.1 tag: `clientopcodes.cpp` (C→S channel/reliability table),
`serveropcodes.cpp` (S→C table), `networkprotocol.h` (field specs), `networkpacket.cpp`
(framing), `mtp/impl.cpp` + `mtp/threads.cpp` (wrapping), handler code in `client.cpp` /
`clientpackethandler.cpp` / `serverpackethandler.cpp`. Layer numbers = B.9.)*

### D.0 Conventions (read once)

- All integers **big-endian**. `u16 len` + bytes = Luanti `string`; wstring = UTF-16.
- Peer ids: `0` = first contact, `1` = server, `N` = the id the server assigned you.
- **Channels are per-direction.** C→S uses `serverCommandFactoryTable`
  (`clientopcodes.cpp`); S→C uses `clientCommandFactoryTable` (`serveropcodes.cpp`).
  The same opcode number can ride different channels in the two directions —
  e.g. INIT is C→S **ch1**, but HELLO (its answer) is S→C **ch0**.
- RELIABLE seqnums: per channel, start at **65500** (`FF 5C`), +1 per reliable send.
  SPLIT messages have their own per-channel *split* seqnum. ACKs carry the seqnum of
  the RELIABLE packet being acknowledged.
- **CONTROL packets (ACK/SET_PEER_ID/PING/DISCO) are sent raw** — the type byte sits
  directly after the base header (no ORIGINAL wrapper), so the receiver's router
  dispatches them internally. Regular packets get an ORIGINAL wrapper (or SPLIT chunks).
- Large packets → SPLIT: `chunksize_max = max_packet_size − 10` (reliable: base 7 +
  reliable 3) or `− 7` (unreliable: base only). Each chunk is its own datagram; reliable
  chunks get their own seqnum + ACK. Reassembled in `IncomingSplitBuffer`.
- ⚠️ `networkprotocol.h` comments say **"f1000"** for some float fields (MOVEMENT,
  TIME_OF_DAY speed, AUTH_ACCEPT interval, MOVE_PLAYER "v3f1000"). **Legacy/wrong:**
  `NetworkPacket::operator<</>>(float)` = `writeF32/readF32` — plain **f32 BE**
  (`networkpacket.cpp:300,360`). F1000 (s32÷1000) exists in `serialize.h` but the
  NetworkPacket float operators don't use it.
- ⚠️ MEDIA_PUSH: `networkprotocol.h` lists `token` before `cached`; the client handler
  reads **cached before token** (`clientpackethandler.cpp:1700-1703`). Code wins.
- See B.9 for some packet layout

### D.1 Phase 1 — bootstrap + MTP control

**1. Dummy packet** (C→S, first contact — RELIABLE, ch0, peer 0)

```
Layer 1: [4F 45 74 03] [00 00 peer=0 "new"] [00 ch0 gameplay]
Layer 2: [03 RELIABLE] [FF 5C seq=65500]
Layer 3: [01 ORIGINAL] — empty payload (command 0 serializes to 0 bytes)
Layer 4: — none (no Luanti packet at all)
wire: 7+3+1 = 11 B (+ IP/UDP 28 B)
```
Purpose: trigger the server's `createPeer()` at datagram level (`threads.cpp:526-529`,
`963-979`) → answer is packet 2. If the answer is lost, the server re-sends it on your
next packet (recognized by sender address).

**2. CONTROL SET_PEER_ID** (S→C — RELIABLE, ch0, from peer 1)

```
Layer 1: [4F 45 74 03] [00 01 peer=1 server] [00 ch0]
Layer 2: [03 RELIABLE] [seq]
Layer 3: raw RELIABLE payload, NO ORIGINAL wrapper (createPeer uses raw=true):
         [00 CONTROL] [01 SET_PEER_ID]
Layer 4 (the payload): [N N u16 assigned peer id]
wire: 7+3+2+2 = 14 B
```
Client: `SetPeerID(N)` (`impl.cpp:1600-1607`). From here every packet carries peer N.

**3. CONTROL PING** (both directions, every 5 s — unreliable queue, no seqnum)

```
Layer 1: [4F 45 74 03] [peer] [ch0]
Layer 2: [00 CONTROL] [02 PING] — no payload
wire: 9 B
```
Measures RTT (`PING_INTERVAL 5.0f`, `impl.cpp:1040-1041`); feeds resend timers
(min 0.1 s → max 2.0 s, ×2, scale 1.5).

**4. CONTROL ACK** (both directions, one per RELIABLE packet received)

```
Layer 1: [4F 45 74 03] [peer] [ch of the acked packet]
Layer 2: [00 CONTROL] [00 ACK]
Layer 3: raw, unreliable queue ("send acks immediately", threads.cpp:775)
Layer 4 (payload): [u16 seqnum of the RELIABLE being acked]
wire: 11 B
```
Removes the packet from the retransmit buffer (`impl.cpp:1650-1655`).

### D.2 Phase 2 — handshake + auth

**5. TOSERVER_INIT** (C→S — ch1 **UNRELIABLE**, resent every 1.5 s until answered)

```
Layer 1: [4F 45 74 03] [N N peer=you] [01 ch1 lifecycle]
Layer 2: [01 ORIGINAL]
Layer 3: ORIGINAL payload = the Luanti packet
Layer 4: [00 02 cmd=TOSERVER_INIT] [ser_ver u8] [00 00 unused u16]
         [00 25 min_proto u16=37] [00 37 max_proto u16=55]
         [u16 len][name bytes]
wire: 19 + len(name) B
```
(`client.cpp:1214-1223`; retry loop `client.cpp:456-467`.) Server answers with packet 6.

**6. TOCLIENT_HELLO** (S→C — ch0 RELIABLE)

```
Layer 1: [4F 45 74 03] [00 01 peer=1] [00 ch0]
Layer 2: [03 RELIABLE] [seq]
Layer 3: [01 ORIGINAL] [Luanti packet]
Layer 4: [00 02 cmd=TOCLIENT_HELLO] [deployed ser_ver u8] [00 00 unused u16]
         [deployed proto_ver u16=55] [auth_mechs u32 bitmask] [00 00 unused string]
wire: 24 B
```
(`serverpackethandler.cpp:258-262`.) The `auth_mechs` bitmask picks your branch (7a/7b).

**7a. TOSERVER_FIRST_SRP** (C→S — ch1 RELIABLE; new account / empty password)

```
Layer 4: [00 50 cmd=FIRST_SRP] [salt: u16 len + bytes] [verifier: u16 len + bytes]
         [is_empty u8]
```
(`networkprotocol.h:897-899`.) Server **stores the verifier and accepts — no proof step**.
`disallow_empty_password` → EMPTY_PASSWORD denial.

**7b. SRP flow** (existing account with a password) — three packets:

```
TOSERVER_SRP_BYTES_A  (C→S, ch1 R): [00 51] [bytes_A: u16 len + Bignum A bytes]
                                    [current_login_based_on u8: 0=legacy, 1=SRP]
TOCLIENT_SRP_BYTES_S_B (S→C, ch0 R): [00 60] [bytes_s: u16 len + bytes]
                                     [bytes_B: u16 len + bytes]
TOSERVER_SRP_BYTES_M  (C→S, ch1 R): [00 52] [bytes_M: u16 len + proof bytes]
```
SRP-6a SHA-256 / NG-2048; bignums ride as length-prefixed byte strings. Server verifies
(session params `serverpackethandler.cpp:1611`); wrong password → denial.

**8. TOCLIENT_AUTH_ACCEPT** (S→C — ch0 RELIABLE, on success)

```
Layer 4: [00 03 cmd=AUTH_ACCEPT] [v3f unused = 12×00] [map_seed u64]
         [send_interval f32] [sudo_mechs u32]
wire: 30 B of Layer 4
```
(`clientpackethandler.cpp:139-140`.) `send_interval` = your PLAYERPOS cadence.
*Failure instead:* **TOCLIENT_ACCESS_DENIED** (S→C, ch0 R): `[00 0A] [reason u8]
[custom: u16 len + bytes] [reconnect bool u8]`; legacy variant 0x35: `[u16 len + wstring]`.

**9. TOSERVER_INIT2** (C→S — ch1 RELIABLE)

```
Layer 4: [00 11 cmd=INIT2] [optional lang: u16 len + bytes]
```
Server reads `lang` only if the packet has bytes (`serverpackethandler.cpp`). After this
the content burst (10–15) flows.

### D.3 Phase 3 — content sync (exact server order)

**10. TOCLIENT_ITEMDEF** (S→C — ch0 R; large → SPLIT across datagrams)

```
reassembled Layer 4: [00 3d cmd=ITEMDEF] [u32 len] [zstd(ItemDefManager) bytes]
per-datagram wire:   [4F 45 74 03][00 01][00 ch0]      base
                     [03 RELIABLE][seq]                 own seqnum + ACK
                     [02 SPLIT][split_seq][chunk_count][chunk_num][slice]
```

**11. TOCLIENT_NODEDEF** (S→C — ch0 R): identical shape, `[00 3a]` + zstd(NodeDefManager).

**12. TOCLIENT_ANNOUNCE_MEDIA** (S→C — ch0 R, proto ≥ 48)

```
Layer 4: [00 3c] [u32 len + zstd(name array: u16 count + names)]
         [sha1[20] raw, one per file] [remote URL string: u16 len + bytes, comma-sep]
```
(proto < 48: `[u16 count]` then `(name string + base64-sha1 string)` per file.)
Client checks its cache by sha1; missing files → packet 13 or 14.

**13. TOSERVER_REQUEST_MEDIA** (C→S — ch1 R, only for missing files)

```
Layer 4: [00 40] [u16 numfiles] [per file: u16 len + name bytes]
```

**14. TOCLIENT_MEDIA** (S→C — **ch2** R; note the channel!)

```
Layer 4: [00 38] [u16 num_bunches] [u16 bunch_i] [u32 num_files in this bunch]
         [per file: u16 len + name + u32 len + zstd(data)]
```
Bunches split big transfers; a bunch can itself span datagrams via SPLIT.

**15. TOCLIENT_MOVEMENT** (S→C — ch0 R)

```
Layer 4: [00 45] [12 × f32]: accel_default, accel_air, accel_fast, speed_walk,
         speed_crouch, speed_fast, speed_climb, speed_jump, liquid_fluidity,
         liquid_fluidity_smooth, liquid_sink, gravity
wire: 2 + 48 = 50 B
```
(`clientpackethandler.cpp:488-500`; client multiplies by BS on apply.)

**16. TOCLIENT_TIME_OF_DAY** (S→C — ch0 R)

```
Layer 4: [00 29] [u16 time (0–23999)] [f32 time_speed]
```
Client advances time locally between updates (`clientpackethandler.cpp:380-383`).

**17. TOCLIENT_CSM_RESTRICTION_FLAGS** (S→C — ch0 R)

```
Layer 4: [00 2a] [u32 flags]
```

**18. TOSERVER_CLIENT_READY** (C→S — ch1 R; sent only after ALL content is processed)

```
Layer 4: [00 43] [major u8] [minor u8] [patch u8] [00 reserved u8]
         [u16 len + version string] [u16 FORMSPEC_API_VERSION]
```
(`client.cpp:1443-1455`, called from `afterContentReceived` `client.cpp:1935`.)

**19. TOCLIENT_UPDATE_PLAYER_LIST** (S→C — ch0 R)

```
Layer 4: [00 56] [u8 type (PLAYER_LIST_INIT)] [u16 count]
         [per player: u16 len + name bytes]
```
Triggers player emergence (StageTwoClientInit).

**20. TOCLIENT_BLOCKDATA** (S→C — **ch2** R; the world)

```
Layer 4: [00 20] [v3s16 pos (6 B)] [REST OF PACKET = serialized MapBlock]
```
**No length prefix** — the mapblock blob is the remainder of the datagram
(`clientpackethandler.cpp:294-310`: `getRemainingNoCopy()` → `deSerialize`).
Zstd per server config. More BLOCKDATA keeps arriving as you move.

**21. TOSERVER_GOTBLOCKS / DELETEDBLOCKS** (C→S — ch2 R, acks for 20)

```
Layer 4: [00 24] [u8 count] [count × v3s16 absolute block pos]
```
(`serverpackethandler.cpp:417-431`; DELETEDBLOCKS 0x25 same shape.)

### D.4 Phase 4 — steady state

**22. TOSERVER_PLAYERPOS** (C→S — ch0 **UNRELIABLE**, at send_interval, only when changed)

```
Layer 1: [4F 45 74 03] [N N] [00 ch0]
Layer 2: [01 ORIGINAL]
Layer 4: [00 23] [u32 blob_len] [movement blob]
movement blob (writePlayerPos, client.cpp:1098-1130):
  [pos v3s32 ×100 (12 B)] [speed v3s32 ×100 (12 B)] [pitch s32 ×100] [yaw s32 ×100]
  [keyPressed u32] [fov u8 = min(255, radians×80)] [wanted_range u8 = ceil(blocks/16)]
  [camera-inverted flag]
```
Server reads ps/ss/pitch/yaw (÷100) + fov (`serverpackethandler.cpp:437+`).

**23. TOSERVER_INTERACT** (C→S — ch0 R; the ONLY path for punch/dig/place/use)

```
Layer 4: [00 39] [u8 action] [u16 item (wield idx)]
         [u32 plen + PointedThing blob] [u32 mlen + movement blob (same as 22)]
```
(`client.cpp:1149-1177`.) Server validates (privileges/protection/reach), then echoes
ADDNODE/REMOVENODE back.

**24. TOCLIENT_MOVE_PLAYER** (S→C — ch0 R, position corrections)

```
Layer 4: [00 34] [v3f pos (3 × f32)] [f32 pitch] [f32 yaw]   ← plain f32, not "v3f1000"
```
(`clientpackethandler.cpp:572-580`.)

**25. TOCLIENT_ACTIVE_OBJECT_REMOVE_ADD** (S→C — ch0 R, spawns/despawns)

```
Layer 4: [00 31] [u16 removed_count] [u16 id × removed_count]
         [u16 added_count] [per added: u16 id + u8 type + u32 len + init blob]
```

**26. TOCLIENT_ACTIVE_OBJECT_MESSAGES** (S→C — ch0 R; may also go unreliable over ch1)

```
Layer 4: [00 32] [while bytes remain: u16 id + u16 len + message bytes]
```
**Entity positions ride here** — there is no position packet
(`clientpackethandler.cpp:476-486`, `deSerializeString16`).

**27. TOCLIENT_ADDNODE / REMOVENODE** (S→C — ch0 R, world edits)

```
ADDNODE   [00 21] [v3s16 pos] [param0 u8] [param1 u8] [param2 u8] [keep_metadata u8]
REMOVENODE [00 22] [v3s16 pos]
```

**28. Chat** — TOSERVER_CHAT_MESSAGE (C→S, ch0 R): `[00 32] [u16 len + wstring message]`
(`client.cpp:1399-1401`). TOCLIENT_CHAT_MESSAGE (S→C, ch0 R):
`[00 2f] [u8 version=1] [u8 message_type] [u16 len + wstring sendername (empty/unused)]
[u16 len + wstring message] [u64 unix timestamp]`.

**29. Vitals** — TOCLIENT_HP `[00 33] [u16]`, TOCLIENT_BREATH `[00 4e] [u16]`,
TOCLIENT_PRIVILEGES `[00 41] [u16 count] [per: u16 len + name]` (all S→C, ch0 R).

**30. Formspecs** — TOCLIENT_SHOW_FORMSPEC (S→C, ch0 R): `[00 44] [u32 len + formspec]
[u16 len + formname]`. Events go back as key/value maps (no dedicated opcode):
TOSERVER_INVENTORY_FIELDS `[00 3c] [formname string] [u16 field count] [per field:
u16 klen + key + u16 vlen + value]`; TOSERVER_NODEMETA_FIELDS `[00 3b] [v3s16 pos]
[formname string] [fields…]` (C→S, ch0 R; `client.cpp:1315-1347`).

**31. TOCLIENT_PLAY_SOUND** (S→C — ch0 R; may be sent unreliable)

```
Layer 4: [00 3f] [s32 server_id] [u16 len + name] [f32 gain] [u8 type 0=local/1=pos/2=obj]
         [v3f pos (node-space)] [u16 object_id] [u8 loop] [f32 fade] [f32 pitch]
         [u8 ephemeral] [f32 start_time]
```

**32. Inventory** — TOCLIENT_INVENTORY (S→C, ch0 R): `[00 27] [u32 len + serialized
inventory] [u8 skip_wield_anim]`. Client→server: TOSERVER_INVENTORY_ACTION `[00 31]`,
TOSERVER_PLAYERITEM `[00 37]` (C→S, ch0 R; exact layouts in `networkprotocol.h`).

**33. Dynamic media** — TOCLIENT_MEDIA_PUSH (S→C, ch0 R): `[00 2c] [raw_hash string (20 B)]
[filename string] [cached u8] [token u32]` (proto ≥ 40; < 40: `[cached u8]` + filedata
long-string instead of token). Client fetches/loads, then confirms with
TOSERVER_HAVE_MEDIA (C→S, **ch2** R): `[00 41] [u8 count ≤ 255] [u32 token × count]`.

### D.5 Quick channel cheat-sheet (verified tables)

| C→S (serverCommandFactoryTable) | ch/rel | S→C (clientCommandFactoryTable) | ch/rel |
|---|---|---|---|
| INIT 0x02 | 1 / **unrel** | HELLO 0x02 | 0 / R |
| INIT2 0x11 | 1 / R | AUTH_ACCEPT 0x03 | 0 / R |
| FIRST_SRP 0x50, SRP_A 0x51, SRP_M 0x52 | 1 / R | ACCESS_DENIED 0x0A | 0 / R |
| REQUEST_MEDIA 0x40, CLIENT_READY 0x43 | 1 / R | ITEMDEF 0x3D, NODEDEF 0x3A | 0 / R |
| PLAYERPOS 0x23 | 0 / **unrel** | ANNOUNCE_MEDIA 0x3C, MOVEMENT 0x45 | 0 / R |
| INTERACT 0x39, CHAT 0x32, INVENTORY_ACTION 0x31 | 0 / R | TIME_OF_DAY 0x29, CSM 0x2A | 0 / R |
| PLAYERITEM 0x37, DAMAGE 0x35, NODEMETA/INV_FIELDS 0x3b/3c | 0 / R | MOVE_PLAYER 0x34, ADDNODE 0x21 | 0 / R |
| MODCHANNEL 0x17–19 | 0 / R | ACTIVE_OBJECT 0x31/0x32, HP 0x33 | 0 / R |
| GOTBLOCKS 0x24, DELETEDBLOCKS 0x25, HAVE_MEDIA 0x41 | 2 / R | MEDIA 0x38, **BLOCKDATA 0x20** | **2 / R** |
| REMOVED_SOUNDS 0x3a, UPDATE_CLIENT_INFO 0x53 | 2 / R | PLAY_SOUND 0x3F, FORMSPEC 0x44, CHAT 0x2F | 0 / R |

Rule of thumb (from the table comment, `clientopcodes.cpp:120-126`): **ch1 = init/auth,
ch2 = acks/bulk, ch0 = everything else** — and packets operating on the same objects
must stay in the same channel (ordering is only guaranteed per channel).
