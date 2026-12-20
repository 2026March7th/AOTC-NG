import concurrent.futures,hashlib,os,subprocess,zipfile,re,json
from pathlib import Path
def check(line):
    pkg,name,ver,url=line.split("\t")
    record=dict(package=pkg,version=ver,name=name,url=url)
    assert re.fullmatch('[A-Za-z0-9._]+',pkg) and url.startswith('https://imtt.dd.qq.com/')
    p=Path(pkg+'.apk')
    def task():
        res=subprocess.run(['curl','-fsSL','--proto','=https','--max-time','175','--retry','1','--retry-max-time','100','--connect-timeout','9','--max-filesize','980000000','-o',str(p),url])
        if res.returncode:return 'curl-'+str(res.returncode)
        md5=hashlib.md5(usedforsecurity=False)
        sha=hashlib.sha256()
        with p.open('rb') as fp:
            for block in iter(lambda:fp.read(1048576),b''):
                md5.update(block);sha.update(block)
        record['sha256']=sha.hexdigest()
        if md5.hexdigest().upper()!=url.split('/')[-1].split('.')[0].upper():return 'digest'
        with zipfile.ZipFile(p) as z:
            abis=sorted({n.split('/')[1] for n in z.namelist() if n.startswith('lib/') and n.endswith('.so')})
        record['abi']=abis
        if 'arm64-v8a' not in abis or any(a.startswith('x86') for a in abis):return 'abi'
        bt=Path(os.environ['ANDROID_HOME'])/'build-tools/34.0.0'
        raw=subprocess.run([bt/'aapt','dump','badging',p],capture_output=True,timeout=20).stdout.decode(errors='replace')
        if not raw.startswith("package: name='"+pkg+"' "):return 'package'
        record['manifest']=raw.splitlines()[0][:190]
        sign=subprocess.run([bt/'apksigner','verify','--print-certs',p],capture_output=True,timeout=60)
        if sign.returncode:return 'signature'
        record['cert']=re.search(r'certificate SHA-256 digest: ([a-f0-9]+)',sign.stdout.decode())[1]
        return 'verified'
    try:record['result']=task()
    except Exception as e:record['result']=str(e)[:80]
    finally:p.unlink(missing_ok=True)
    print(pkg,record['result'],record.get('abi'),flush=True)
    return record
lines=Path("candidates.tsv").read_text().splitlines()[int(os.environ['S'])::int(os.environ['N'])]
with concurrent.futures.ThreadPoolExecutor(3) as ex,open('catalog.jsonl','w') as out:
    for r in ex.map(check,lines):print(json.dumps(r,ensure_ascii=False),file=out,flush=True)
