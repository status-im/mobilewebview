# End-to-end scenarios

They drive the test-app through its control API (`test-app/agentcontrol.h`) and expect the same from
every engine. The pages come from the app itself (`test-app/testsite.h`), so nothing here needs the
internet, except for the scenarios marked `live`.

## Running

Needs [uv](https://docs.astral.sh/uv/) and a built test-app:

```bash
make build TARGET_OS=macos
uv run --directory test-app/e2e pytest --app="$PWD/build/macos/MobileWebViewTest.app/Contents/MacOS/MobileWebViewTest"
```

- `--app=` and `--results=` take absolute paths, and need the `=`.
- `--desktop` adds the scenarios marked `desktop`. They need the window in front, take pictures of the
  screen, move the mouse, type, make a sound and end processes, so give it only on a machine that nobody
  uses, such as a CI runner.
- Without `--desktop` the app stays silent, starts in the background and leaves your keyboard alone.
- `--live` adds the scenarios marked `live`, `-m live` runs only those. They open dApps of others, so one can
  fail because its site has changed. They connect an account whose key everybody knows, and make no account
  on a site.

One app serves all scenarios, and each opens its screen anew. After a failure the app starts again, and
`results/<scenario>/` has the state of the app, the signals of its views and a picture of its window.
The log of the app is `results/app.log`.

CI runs them all but the `live` ones on every pull request. For those start the workflow "Live dApps", or put
the label `live-dapps` on the pull request.

## Writing one

- Say what a person or the app sees. A check for one engine only belongs to
  `mobilewebview/tests/tst_windows_*` and the like.
- `app.go("/page/One")` loads and waits, `app.invoke("…")` does what a button of the screen does,
  `app.screen` is what the screen itself knows, `app.view` has the properties of its view.
- What an engine cannot do by design is a capability: `@pytest.mark.needs("findSupported")` skips the
  scenario where `MobileWebViewCapabilities` says false.
- What it should do and does not yet goes to `known_gaps.txt`. The scenario still runs there and one of
  its checks has to fail; when it passes, the run fails until the line is gone, unless its reason starts
  with "sometimes". An app that ends or refuses a call (`AppError`) is never a known gap.
