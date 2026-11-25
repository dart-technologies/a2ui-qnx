# qnx/ — thin QNX adapter (planned)

- Channel server: `ChannelCreate` / `MsgReceive` / `MsgReply` round-trip.
- Resource-manager frontend: `resmgr_attach` as `/dev/a2ui`, same contract.

Both call into `core/`; no policy logic here. Codelab steps 9–10.
Required (not optional): the Best Use of QNX-specific Technologies bonus names
message passing and resource managers explicitly.
