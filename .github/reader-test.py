import pathlib, re, sys, time, subprocess as sp, xml.etree.ElementTree as ET
mode = sys.argv[1]
pkg = 'org.koreader.launcher'
out = pathlib.Path('evidence') / mode
out.mkdir(exist_ok=True)
def cmd(*args, timeout=12):
    try:
        p = sp.run(['adb', *args], capture_output=True, timeout=timeout)
        return (p.stdout+p.stderr).decode(errors='replace').strip()
    except sp.TimeoutExpired:
        print('timeout',args)
        return ''
def sh(s, **kw): return cmd('shell',s,**kw)
def pic(tag):
    p=sp.run(['adb','exec-out','screencap','-p'],capture_output=True,timeout=12)
    (out/(tag+'.png')).write_bytes(p.stdout)
    print(mode,tag,sh('pidof '+pkg),len(p.stdout))
def click(label):
    xml=sh('uiautomator dump /sdcard/reader.xml >/dev/null && cat /sdcard/reader.xml')
    for n in ET.fromstring(xml).iter('node'):
        if label.lower() in n.get('text','').lower():
            a,b,x,y=map(int,re.findall(r'\d+',n.get('bounds')))
            print('click',label)
            sh(f'input tap {(a+x)//2} {(b+y)//2}')
            return
    raise RuntimeError('missing '+label)
def snapshot(tag):
    pid=sh('pidof '+pkg)
    if pid.isdigit():
        (out/(tag+'.txt')).write_text(sh('debuggerd -b '+pid,timeout=20))
def log(tag):
    s=cmd('logcat','-d',timeout=25)
    (out/(tag+'.log')).write_text(s)
    ls=[l for l in s.splitlines() if re.search(r'aotc-(debug|fatal|diag)| F (libc|DEBUG)|ANR in org.koreader|FATAL EXCEPTION|Error loading|ReaderUI|KOReader:|LuaJIT:',l)]
    for l in [x for x in s.splitlines() if re.search(r'aotc-guest|Missing dlsym|aotc-debug: stack|aotc-fatal|ANR in org.koreader|Fatal signal',x)][-11:]:print(l[:240])
    print('interesting lines',len(ls))
    for l in [l for l in ls if re.search('aotc-debug|aotc-fatal|BOOTSTRAP|ANR in org.koreader|F libc|Abort message|Error loading',l)][:36]:print(l[:240])
    for l in ls[-9:]:print(l[:240])
sh('pm clear '+pkg)
for perm in ('READ_EXTERNAL_STORAGE','WRITE_EXTERNAL_STORAGE'):sh('pm grant '+pkg+' android.permission.'+perm)
cmd('logcat','-c')
print('ABI',sh('dumpsys package '+pkg+' | grep -E "primaryCpuAbi|versionName" | head -2'))
try:
    print(sh('appops set --uid '+pkg+' MANAGE_EXTERNAL_STORAGE allow'))
    print(sh('appops get --uid '+pkg+' MANAGE_EXTERNAL_STORAGE'))
    log('permission')
    cmd('logcat','-c')
    print(sh('am start -a android.intent.action.VIEW -d file:///sdcard/Download/chapter.txt -t text/plain -n '+pkg+'/.MainActivity'))
    time.sleep(32)
    pic('startup')
    pid0=sh('pidof '+pkg)
    if not sh('pidof '+pkg):sys.exit(2)
    if mode!='stock':snapshot('early')
    time.sleep(30)
    pic('intro')
    sh('input tap 535 900',timeout=10)
    time.sleep(6)
    pic('page')
    if not sh('pidof '+pkg):sys.exit(2)
    sh('input tap 946 905',timeout=8)
    time.sleep(12)
    pic('forward')
    sh('input tap 110 900',timeout=8)
    time.sleep(7)
    pic('back')
    sh('input tap 540 135',timeout=8)
    time.sleep(19)
    pic('menu')
    if mode!='stock':snapshot('late')
    top=sh('dumpsys activity activities | grep mResumedActivity | head -1')
    print(top)
    assert pkg in top and 'CrashReport' not in top and pid0==sh('pidof '+pkg)
    assert 'ANR in '+pkg not in cmd('logcat','-d',timeout=25)
    assert len({(out/(x+'.png')).read_bytes() for x in ('forward','page','menu')})==3, 'no page/menu change'
finally:
    log('reader')
    trace=sh('ls -la /sdcard/koreader; tail -n 90 /sdcard/koreader/crash.log')
    (out/'trace.txt').write_text(trace)
    print(trace[-1500:])
    print(sh('dumpsys activity exit-info '+pkg+' | head -40'))
    sh('am force-stop '+pkg)





