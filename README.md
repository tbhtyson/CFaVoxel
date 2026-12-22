# CFAVoxel
CFAVoxel, formerly known as Peranti, is a Luanti-compatible client written in C with SDL_GPU. It doesn't have any functionality yet.
Use ` git submodule update --init --recursive` to clone it.
## Checklist
| Item | Done |
| :--- | ---: |
| Setup | [x] |
| Read Docs | [ ] | (https://docs.luanti.org/for-engine-devs/network-protocol/)
| MTP Reliablity layer (UDP) | [ ] |
| RX/TX hello handshake | [ ] |
| Rotate Cube | [ ] |
| Walk/place/break in premade world | [ ] |
| SRP Auth and negotiate protocol version | [ ] |
| receive media | [ ] |
| de-zstd blocks and parse def tables | [ ] |
| inventory packets + place&break nodes | [ ] |
| formspecs | [ ] |
| send movement to server | [ ] |
| chat | [ ] |
| Fully compatible!!! | [ ] |

After full compat, optimize until a PS3 gets 30 fps at 8 mapblock^3 render distance and i3-12100 with arc b570 gets 60 fps at 64 mapblocks^3. Then, Android/iOS/Web version after announcement and discord/irc/luanti server. See https://docs.luanti.org/for-engine-devs/network-protocol/ for network docs.
