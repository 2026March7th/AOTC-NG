import subprocess as sp, sys, re, time, pathlib, hashlib, xml.etree.ElementTree as ET
mode=sys.argv[1]
def adb(*args,timeout=10,raw=False):
    p=sp.run(['adb',*args],capture_output=True,timeout=timeout)
    return p.stdout if raw else (p.stdout+p.stderr).decode(errors='replace').strip()
def shell(s):
    return adb('shell',s)
def snap(tag):
    image=adb('exec-out','screencap','-p',raw=True)
    (root/(tag+'.png')).write_bytes(image)
    xml=shell('uiautomator dump /sdcard/aotc-screen.xml >/dev/null && cat /sdcard/aotc-screen.xml')
    (root/(tag+'.xml')).write_text(xml)
    try: tree=ET.fromstring(xml)
    except Exception: return []
    nodes=[(n.get('text') or n.get('content-desc') or n.get('resource-id'),n.get('bounds'),n.get('clickable')) for n in tree.iter('node')]
    print(tag,[(a,b) for a,b,c in nodes if a][:11])
    return nodes
def click(nodes, options):
    for opt in options:
        for text,bounds,c in nodes:
            if text and re.search(opt,text,re.I):
                a,b,x,y=map(int,re.findall(r'\d+',bounds))
                print('tap',text,(a+x)//2,(b+y)//2)
                shell(f'input tap {(a+x)//2} {(b+y)//2}')
                return True
    return False
def check(pkg):
    print('APP',mode,pkg)
    shell('pm clear '+pkg)
    for perm in ('READ_EXTERNAL_STORAGE','WRITE_EXTERNAL_STORAGE'):
        shell('pm grant '+pkg+' android.permission.'+perm)
    print(shell("dumpsys package "+pkg+" | grep -E 'primaryCpuAbi|versionName' | head -2"))
    adb('logcat','-c')
    comp=shell("cmd package resolve-activity --brief -a android.intent.action.MAIN -c android.intent.category.LAUNCHER "+pkg+" | tail -1")
    print(shell('am start -n '+comp))
    time.sleep(6)
    for step in range(4):
        pid=shell('pidof '+pkg).split(' ')[0]
        if not pid.isdigit(): print('not running',pkg);break
        if step==0:
            print('MAPS',shell(f"grep -E 'libaotc.so|libndk_translation.so|libhoudini.so' /proc/{pid}/maps | head -2"))
        nodes=snap('step'+str(step))
        if step==3: break
        if not click(nodes,['^allow$','^ok$','^continue$','while using','not now','Download','demo.wav','chapter.txt','Settings','Preferences','more options','^Audio$','^Video$','Open file','menu']):
            if step==0:
                print('tap center');shell('input tap 540 950')
            elif 'mpv' in pkg:
                print(shell('am start -a android.intent.action.VIEW -d file:///sdcard/Download/demo.wav -t audio/wav -p '+pkg))
            else: shell('input tap 80 160')
        time.sleep(2)
    print(shell('dumpsys activity activities | grep mResumedActivity | head -1'))
for pkg in ['is.xyz.mpv','org.koreader.launcher']:
    root=pathlib.Path('evidence')/(mode+'-'+pkg)
    root.mkdir(exist_ok=True)
    try: check(pkg)
    except Exception as e: print('ERROR',e)
    log=adb('logcat','-d')
    (root/'logcat.txt').write_text(log)
    print('\n'.join(l[:320] for l in log.splitlines() if re.search(r'aotc-| F DEBUG|UnsatisfiedLinkError|FATAL EXCEPTION|Fatal signal|NativeBridge|dlopen failed|cannot locate symbol',l,re.I))[-2000:])
    shell('am force-stop '+pkg)
