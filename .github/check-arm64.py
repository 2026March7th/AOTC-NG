import subprocess as sp, sys, re, time, pathlib, hashlib, xml.etree.ElementTree as ET
mode=sys.argv[1]
passed=set()
def adb(*args,timeout=12,raw=False):
    p=sp.run(['adb',*args],capture_output=True,timeout=timeout)
    return p.stdout if raw else (p.stdout+p.stderr).decode(errors='replace').strip()
def shell(s):
    return adb('shell',s)
def snap(tag):
    image=adb('exec-out','screencap','-p',raw=True)
    (root/(tag+'.png')).write_bytes(image)
    xml=shell('rm -f /sdcard/aotc-screen.xml; uiautomator dump /sdcard/aotc-screen.xml >/dev/null && cat /sdcard/aotc-screen.xml')
    (root/(tag+'.xml')).write_text(xml)
    try: tree=ET.fromstring(xml)
    except Exception: return []
    nodes=[(n.get('text') or n.get('content-desc') or n.get('resource-id'),n.get('bounds'),n.get('clickable')) for n in tree.iter('node')]
    print(tag,[a[:58] for a,b,c in nodes if a and ':id/' not in a][:13])
    return nodes
def click(nodes, options):
    for opt in options:
        for text,bounds,c in nodes:
            if text and ':id/' not in text and re.search(opt,text,re.I):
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
    pure=pkg.startswith('org.aotc.')
    time.sleep(2 if pure else 5)
    for step in range(3 if pure else 6):
        pid=shell('pidof '+pkg).split(' ')[0]
        if not pid.isdigit(): print('not running',pkg);break
        if step==0:
            print('MAPS',shell(f"grep -E 'libaotc.so|libndk_translation.so|libhoudini.so' /proc/{pid}/maps | head -2"))
        nodes=snap('step'+str(step))
        if pure:
            expected={'calc':['Double and add six','Result 12','Result 14'],
                      'text':['Format text','Result Sample 3','Result Sample 4'],
                      'zlib':['Compress and restore','Result 515','Result 516']}[pkg.rsplit('.',1)[1]][step]
            if not any(n[0]==expected for n in nodes):print('FAIL UI',mode,pkg,expected);break
            if step==2: print('PASS UI',mode,pkg);passed.add(pkg);break
            click(nodes,['^'+expected+'$'])
            time.sleep(.4)
            continue
        if step==5: break
        if 'mpv' in pkg:
            if step==0: click(nodes,['^settings$'])
            if step==1: click(nodes,['^Video$'])
            if step==2:
                print(shell('am start -a android.intent.action.VIEW -d file:///sdcard/Download/demo.wav -t audio/wav -p '+pkg))
                time.sleep(3)
            if step>=3:
                print('Media session',shell("dumpsys media_session | grep -iE 'package=is.xyz.mpv|state=PlaybackState' | head -4"))
                if not click(nodes,['^pause$','^play$','^OK$']):shell('input keyevent KEYCODE_MEDIA_PLAY_PAUSE')
        else:
            if step==0: click(nodes,['^OK$'])
            if step==1 and click(nodes,['Allow access to manage all files']):
                time.sleep(1)
                shell('input keyevent BACK')
                time.sleep(4)
            if step==2:
                shell('am force-stop '+pkg)
                time.sleep(1)
                print(shell('am start -a android.intent.action.VIEW -d file:///sdcard/Download/chapter.txt -t text/plain -p '+pkg))
                time.sleep(8)
            if step>=3:
                if step==3 and mode=='aotc':
                    (root/'backtrace.txt').write_text(adb('shell','debuggerd -b '+pid,timeout=18))
                if not click(nodes,['^OK$','^continue$','^allow$']):shell('input tap 540 150')
        time.sleep(2)
    print(shell('dumpsys activity activities | grep mResumedActivity | head -1'))
for pkg in ['org.aotc.calc','org.aotc.text','org.aotc.zlib','is.xyz.mpv','org.koreader.launcher']:
    root=pathlib.Path('evidence')/(mode+'-'+pkg)
    root.mkdir(exist_ok=True)
    try: check(pkg)
    except Exception as e: print('ERROR',e)
    log=adb('logcat','-d')
    (root/'logcat.txt').write_text(log)
    print('\n'.join(l[:320] for l in log.splitlines() if re.search(r'aotc-| F DEBUG|UnsatisfiedLinkError|FATAL EXCEPTION|Fatal signal|NativeBridge|dlopen failed|cannot locate symbol',l,re.I))[-2000:])
    shell('am force-stop '+pkg)
if len(passed)!=3: sys.exit("Native compute, JNI string or zlib UI check failed")
