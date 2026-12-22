---
paths:
  - "src/app/remote/**"
  - "include/app/remote/**"
  - "src/app/obs/**"
  - "include/app/obs/**"
  - "src/core/webrtc/**"
  - "include/core/webrtc/**"
  - "src/app/dialogs/RemoteServerSettings.cpp"
  - "src/app/dialogs/ServiceSettings.cpp"
  - "tests/test_remotecontrol.cpp"
  - "tests/test_osc.cpp"
---

# Remote control, OSC, OBS and the phone camera

- **HTTP remote** (`RemoteControlServer`, port 38470): a plain-HTTP, GET-only server. The route table
  and parameter parsing live in `RemoteProtocol` (`matchRoute`, `intParam`, `buildStatusJson`) so
  they are testable without sockets; new routes go in the `Route` enum, `matchRoute`, the server's
  `switch`, and `tests/test_remotecontrol.cpp` (`matchRoute_allRoutes`). The built-in web page
  (`getWebPageHtml`) calls these routes.
- **It has no authentication.** Anyone who can reach the port can cut, take and move the fader. The
  only control is the bind address chosen in `RemoteServerSettings` (`LocalHost` when "localhost only",
  otherwise `Any`) and the firewall prompt. State-changing routes are GETs; keep new ones idempotent
  where possible and do not add file, path or shell access to this server.
- **OSC** (`OscServer`, UDP default 9000, feedback default 9001; settings in `QSettings` `osc/*`):
  binds `AnyIPv4` when enabled, also unauthenticated. `/prism/...` addresses are show control;
  every other address is a control input (`controlValue`, `recentControls`, read by modulators as
  `osc:<address>`). Keep `/prism/` addresses out of control values, as `test_osc.cpp` checks, and
  keep `OscProtocol` a pure codec (malformed packets decode to empty).
- **OBS** (`ObsWebSocketClient`, `ObsIntegration`): Prism is the client of OBS WebSocket (needs
  Qt WebSockets; compiled only with `PRISM_HAVE_OBS_WS`, so guard OBS code with it). The password is
  stored in plain `QSettings`; do not log it.
- **Phone camera** (`WebRtcManager`, `WebRtcPairing`, `WebRtcTlsStore`, `/cam` route): needs
  `PRISM_HAVE_WEBRTC`. Pairing is a random per-session token in the QR URL (`?d=<base64>`); the
  signalling and HTTPS servers use a generated TLS certificate, or an outbound relay (`kDefaultRelayUrl`,
  `scripts/webrtc_signaling_server.py` is the relay). A session token must be checked with
  `hasSession` before any frame or signalling is accepted.
- Remote commands act through `AppController` / `TransitionController`; do not reach into the
  compositor from the servers. Anything remote can do should match what MCP and the GUI do.
- `test_remotecontrol` covers the protocol layer only. `test_osc` binds real UDP port 39231 and
  writes `osc/*` to `QSettings`; a new socket test needs its own port and must restore the settings.
