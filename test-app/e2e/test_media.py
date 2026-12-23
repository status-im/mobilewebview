"""Video and sound: H.264 and AAC."""

import pytest
from testapp import App, wait_until

VIDEO = "document.getElementById('video')"


@pytest.mark.needs("inPageMediaPlaybackSupported")
def test_clip_plays_to_its_end(app: App) -> None:
    app.open("media")
    app.invoke("play")
    wait_until(lambda: app.js(f"{VIDEO}.ended"), "the end of the clip")
    assert app.js(f"[{VIDEO}.videoWidth, {VIDEO}.videoHeight]") == [160, 90]


@pytest.mark.needs("playingAudioSupported")
def test_app_knows_when_a_page_sounds(app: App) -> None:
    app.open("media")
    assert not app.view["playingAudio"]
    app.invoke("play")
    wait_until(lambda: app.view["playingAudio"], "the sound")
    wait_until(lambda: not app.view["playingAudio"], "the silence after the clip")
