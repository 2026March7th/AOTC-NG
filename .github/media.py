import subprocess, pathlib, time, re, json, sys
mode = sys.argv[1]
base = pathlib.Path("evidence") / mode
def adb(*args):
    try:
        return subprocess.run(["adb", *args], capture_output=True, timeout=30).stdout.decode(errors='replace').strip()
    except subprocess.TimeoutExpired:
        return "TIMEOUT"
def sh(cmd): return adb("shell",cmd)
for pkg, kind, name in [('com.github.stsaz.phiola','audio/wav','bridge.wav'),('com.nkls.nekovideo','video/mp4','bridge.mp4'),('com.brouken.player','video/mp4','bridge.mp4')]:
    folder = base / pkg
    folder.mkdir(parents=True, exist_ok=True)
    def snap(tag):
        path = folder/(tag+'.png')
        with path.open('wb') as f: subprocess.run(['adb','exec-out','screencap','-p'],stdout=f,timeout=15)
        top = sh('dumpsys activity activities | grep mResumedActivity | head -1')
        sess = sh('dumpsys media_session')
        (folder/(tag+'.txt')).write_text(top+'\n'+sess)
        print(mode,pkg,tag,top, [x.strip()[:132] for x in sess.splitlines() if 'state=PlaybackState' in x][:2],flush=True)
        (folder/(tag+'.xml')).write_text(sh("uiautomator dump /sdcard/media.xml >/dev/null && cat /sdcard/media.xml"))
    try:
        install = adb("install","--abi","arm64-v8a","arm64-v8a/"+pkg+".apk")
        print(pkg,install,flush=True)
        if 'Success' not in install: continue
        print(sh('dumpsys package '+pkg+' | grep primaryCpuAbi='))
        sh('pm grant '+pkg+' android.permission.READ_EXTERNAL_STORAGE')
        since=sh("date '+%m-%d %H:%M:%S.%3N'")
        print(sh('am start -W -a android.intent.action.VIEW -d file:///sdcard/Download/'+name+' -t '+kind+' -p '+pkg))
        time.sleep(6)
        snap("play1")
        time.sleep(4)
        snap("play2")
        sh('input tap 360 480')
        sh('input keyevent KEYCODE_MEDIA_PAUSE')
        time.sleep(2)
        snap("pause")
        sh('input keyevent KEYCODE_MEDIA_PLAY')
        time.sleep(3)
        snap("resume")
        log=adb('logcat','-t',since)
        (folder/'media.log').write_text('\n'.join(x[:512] for x in log.splitlines()
              if re.search(r'LOAD\]|aotc-fatal|aotc-jni|Fatal signal|FATAL EXCEPTION|AndroidRuntime|[Dd]ecoder|ExoPlayer|AudioTrack|MediaCodec|UnsatisfiedLinkError|dlopen failed|ANR in ',x)))
    except Exception as exc:
        print(pkg,exc,flush=True)
    finally:
        sh("am force-stop "+pkg)
        adb("uninstall",pkg)
