# qnx/ — thin QNX adapter (LANDED, week 2 in progress)

- Channel server (`channel_server.cc`): `name_attach("a2ui")` +
  `MsgReceive`/`MsgReply` round-trip, 64 KiB cap, pulses ignored.
- Resource-manager frontend (`resmgr_frontend.cc`): `resmgr_attach` as
  `/dev/a2ui`; one transaction per open (write request, read reply).
- `a2uid`: both seams in one process (channel on main, resmgr on a thread).
- `a2ui-drive`: the demo client (`--scenario/--mask/--trust/--via`); prints
  the VIDEO-SCRIPT transcript. Client-only: needs just nlohmann/json.
- `jitter_probe`: boot-time RT isolation evidence (SCHED_FIFO watchdog vs
  `driveTransaction` flood); numbers land in `demo/transcript.txt`.
- `Makefile.qnx`: qcc cross builds (`a2uid`, `a2ui-drive`, `tests`).

Both seams call `core/endpoint.h:driveTransaction` — no policy logic here.
Same `core/` test files build for host (CMake) and QNX (this Makefile).
