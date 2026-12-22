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
- [ ] **License decision:** clean-room → MIT/Apache-2.0. Note: Luanti's SRP code is **MIT**
      (portable — step 5), but its MTP/client code is LGPL-2.1 — reimplement MTP from the
      spec (`mtp/internal.h`), don't copy it, if you want a permissive license.
- [ ] Stand up a **local Luanti test server** (`luanti-server`, UDP 30000) + the official
      client as your cross-check oracle.
- [ ] Read: `networkprotocol.h`, `mtp/internal.h`, `doc/protocol.txt` (2011 draft),
      `docs.luanti.org/for-engine-devs/network-protocol/`, `clientiface.h` ASCII diagram.

**Done when:** repo builds; local server reachable. *(Mostly done — repo scaffolding exists.)*

## Step 1.5 — Minimal MTP (reliable UDP)

**Build:** nonblocking UDP socket (POSIX `sendto/recvfrom` / Winsock2), IPv4+IPv6; poll with
timeout alongside `SDL_PumpEvents` (or a net thread + queue).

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

## Dependencies

| Purpose | Pick | License | Status |
|---|---|---|---|
| Windowing/GPU/input | SDL3 | zlib | ✅ vendored (`extern/SDL`) |
| Shader cross-compile | SDL_shadercross | MIT-style | ✅ vendored |
| Math | cglm | MIT | ✅ vendored |
| Images | stb_image | Public domain | ✅ vendored |
| Shader compile (build) | glslangValidator | Khronos | ✅ wired in CMake |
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