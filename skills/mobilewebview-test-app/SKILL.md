---
name: mobilewebview-test-app
description: >-
  Drive the MobileWebView test harness (test-app) from an agent via the
  mobilewebview-test-app MCP server — open feature screens, navigate, eval JS,
  invoke harness actions, read verdicts, screenshot. Use when reproducing or
  verifying MobileWebView behavior in test-app: navigation, find, zoom, cookies,
  localStorage, profile isolation, data clearing, downloads, scripts, messages,
  links, media, local files, or rendering.
---

# MobileWebView test-app (agent control)

Automate the test harness without clicking. The app exposes a localhost
HTTP control API; the MCP server wraps it as tools. The scenarios in
[test-app/e2e](../../test-app/e2e/README.md) use the same API: look there for
what a screen is expected to do.

## Prerequisites

1. **MCP server** — see [test-app/mcp/README.md](../../test-app/mcp/README.md).
   Example Cursor/`mcp.json` entry (repo-relative `--directory`):

```json
{
  "mcpServers": {
    "mobilewebview-test-app": {
      "command": "uv",
      "args": ["run", "--directory", "test-app/mcp", "python", "server.py"]
    }
  }
}
```

Or point any MCP host at `test-app/mcp/mcp.json`.

2. **App running** with control port up:

```bash
cd <repo-root>
make run TARGET_OS=macos
```

Status bar shows `agent :17321 · …`. Override with `MWV_AGENT_PORT` (`0` disables).

3. Confirm tools: `mwv_health` → `ok: true`.

## Workflow

```
mwv_health
mwv_capabilities          # what the engine of this platform can do
mwv_list_screens          # ids: navigation, downloads, data-clearing, …
mwv_open_screen(id)
mwv_state                 # screenId, actions[], webView{}, screen{}, site{}, window{}
mwv_navigate / mwv_invoke / mwv_eval_js / mwv_set_prop
mwv_wait_loaded
mwv_events                # the signals of all views, in their order
mwv_site_requests(path)   # what reached the site of the app
mwv_screenshot → Read the PNG
mwv_go_home or mwv_press_back
```

Prefer **MCP tools** over Accessibility / mouse injection. Prefer `mwv_invoke`
and `mwv_eval_js` over guessing UI coordinates.

## Screen ids

| id | Screen |
|----|--------|
| `navigation` | Navigation & History |
| `find` | Find in page |
| `zoom` | Zoom |
| `cookies` | Cookies |
| `localstorage` | localStorage |
| `profile-isolation` | Profile isolation |
| `data-clearing` | Data clearing |
| `origin` | Origin |
| `user-agent` | User-Agent |
| `messages` | Messages (app ↔ page, by origin) |
| `links` | Links & windows (what a page opens in a new window) |
| `media` | Media |
| `local-files` | Local files (Read Grant, PDF, text) |
| `scripts` | Scripts & isolation |
| `wallet` | Wallet (a dApp asks for an account and a signature) |
| `rendering` | Snapshot & Freeze |
| `downloads` | Downloads |
| `opened-file` | Opened file ("Open with": receipt, in-place read, copy, Web View load) |
| `capabilities` | Capabilities |

## Pages to test on

The app serves a site itself, so nothing depends on the internet. `mwv_state().site` has its
address twice: `url` and `otherUrl` are two sites for the engine. The pages are in
`test-app/web/site/`, and `test-app/testsite.h` lists those that are made on request
(`/page/<title>`, `/headers`, `/redirect/<path>`, `/never`, `/large-<MiB>.bin`, …).

## Downloads harness (example)

```
mwv_open_screen("downloads")
mwv_invoke("accept_mode_auto")
mwv_invoke("url_small")          # also: page, inline, cancel, pause, retry, profile_cancel
# poll mwv_state until screen.verdicts.urlSmall is pass|fail|skip
mwv_screenshot
```

`mwv_state().screen` includes `verdicts`, `details`, and live `downloads[]`.

## Adding agent hooks on a screen

In the screen QML:

```qml
readonly property var agentActions: ({
    "my_action": function() { /* … */ }
})

function agentState() {
    return { /* JSON-serializable snapshot for mwv_state */ }
}
```

Then `mwv_invoke("my_action")` works without MCP changes.

## Control API (without MCP)

`http://127.0.0.1:17321` — `GET /health`, `GET /state`,
`POST /rpc` with `{"method":"…","params":{…}}`.
Methods mirror tool names without the `mwv_` prefix (`open_screen`, `eval_js`, …).

## Gotchas

- App must be running; MCP does not launch it.
- Only one listener per port; quit a previous test-app before relaunch.
- Screens without `agentActions` still support navigate / eval_js when they have a webView.
- `mwv_press_back` tears down the screen webView (same as Menu ←).
- Hot reload / rebuild replaces the process — re-check `mwv_health`.
