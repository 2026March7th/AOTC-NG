# Optional offline media check after normal launcher and background tests.
import re
import time
from drive import adb, foreground, sh, shot


def play(row, folder):
    pkg = row["package"]
    audio = pkg in {"com.kugou.android", "com.tencent.qqmusic", "com.xs.fm"}
    if not audio and pkg not in {"tv.danmaku.bili", "com.tencent.qqlive", "com.ss.android.article.video"}:
        return
    kind, mime, name = ("audio", "audio/mpeg", "tone.mp3") if audio else ("video", "video/mp4", "bars.mp4")
    if not row.get("opened") or not foreground(pkg):
        return
    dest = "/sdcard/Download/" + name
    adb("push", name, dest)
    sh("am broadcast -a android.intent.action.MEDIA_SCANNER_SCAN_FILE -d file://" + dest)
    time.sleep(2)
    collection = "content://media/external/" + kind + "/media"
    files = sh("content query --uri " + collection + " --projection _id:_display_name")
    info = re.search(r"_id=(\d+), _display_name=" + re.escape(name), files)
    if not info:
        row["media"] = "no-fixture"
        return
    uri = collection + "/" + info[1]
    out = sh("am start -W -a android.intent.action.VIEW -p " + pkg + " -d " + uri +
             " -t " + mime + " --grant-read-uri-permission", seconds=24)
    (folder / "view.txt").write_text(out)
    if "Status: ok" not in out:
        row["media"] = "no-handler"
        return
    time.sleep(3)
    if not foreground(pkg):
        row["media"] = "left-app"
        return
    row["media"] = "view"
    uid = re.search(r"\buid:(\d+)", sh("cmd package list packages -U " + pkg + " | grep '^package:" + pkg + " '"))
    for i in range(2):
        shot(folder / ("video%d.png" % i))
        audio_dump = sh("dumpsys audio | grep -E 'state:started|state=started|player.*started'")
        (folder / ("audio%d.txt" % i)).write_text(audio_dump)
        if uid and re.search(r"u/pid:" + uid[1] + r"/\d+.*state:started", audio_dump):
            row["media"] = "audio-active"
        time.sleep(2)
