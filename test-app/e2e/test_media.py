"""Video and sound: H.264 and AAC."""

import pytest
from testapp import App, wait_until

VIDEO = "document.getElementById('video')"


@pytest.mark.needs("inPageMediaPlaybackSupported")
def test_clip_plays_to_its_end(app: App) -> None:
    app.open("media")
    app.js(f"({VIDEO}.volume = 0, true)")
    app.invoke("play")
    wait_until(lambda: app.js(f"{VIDEO}.ended"), "the end of the clip")
    assert app.js(f"[{VIDEO}.videoWidth, {VIDEO}.videoHeight]") == [160, 90]


def test_sound_of_the_clip_is_decoded(app: App) -> None:
    app.open("media")
    app.js(
        "(fetch('/clip.mp4').then((answer) => answer.arrayBuffer())"
        ".then((bytes) => new OfflineAudioContext(1, 1, 44100).decodeAudioData(bytes))"
        ".then((sound) => { window.seconds = sound.duration; }, (error) => { window.seconds = String(error); }), true)"
    )
    assert wait_until(lambda: app.js("window.seconds || null"), "the sound") == pytest.approx(2, abs=0.1)


@pytest.mark.desktop
@pytest.mark.needs("playingAudioSupported")
def test_app_knows_when_a_page_sounds(app: App) -> None:
    app.open("media")
    assert not app.view["playingAudio"]
    before = len(app.events())
    app.invoke("play")
    wait_until(lambda: any(event.endswith(" playingAudio = true") for event in app.events(before)), "the sound")
    wait_until(lambda: not app.view["playingAudio"], "the silence after the clip")
