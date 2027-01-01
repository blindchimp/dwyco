import os, subprocess, time, signal, sys

D = os.environ.get('XFER_TEST_DIR', '/tmp/xfer-test')
XFER = os.path.join(D, 'xfer')
VC = os.path.join(D, 'vc')
PORT_BASE = 19010

def warn_text(data):
    if not data:
        return False
    s = data.decode('utf-8', 'replace').lower()
    needles = ['panic', 'runtime error', 'segmentation fault', 'segfault', 'aborted', 'assertion', 'core dumped', 'fatal', 'terminate called']
    return any(n in s for n in needles)

def one(mode, script, port, timeout=20):
    sp = subprocess.Popen([XFER, D, mode, str(port)], cwd=D,
                          stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    time.sleep(0.10)
    try:
        cp = subprocess.run([VC, script, str(port)], cwd=D,
                            stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                            timeout=timeout)
        crc = cp.returncode
        cout, cerr = cp.stdout, cp.stderr
        ctimeout = False
    except subprocess.TimeoutExpired as e:
        crc = 'TIMEOUT'
        cout = e.stdout or b''
        cerr = e.stderr or b''
        ctimeout = True
    try:
        sout, serr = sp.communicate(timeout=5)
        src = sp.returncode
        stimeout = False
    except subprocess.TimeoutExpired:
        sp.kill()
        sout, serr = sp.communicate()
        src = 'KILLED'
        stimeout = True
    bad = (crc != 0 or src != 0 or ctimeout or stimeout or
           warn_text(cout) or warn_text(cerr) or warn_text(sout) or warn_text(serr))
    return bad, crc, src, cout, cerr, sout, serr

def suite(mode, script, port, iters):
    bads = []
    rc_hist = {}
    for i in range(iters):
        bad, crc, src, cout, cerr, sout, serr = one(mode, script, port)
        rc_hist[(crc, src)] = rc_hist.get((crc, src), 0) + 1
        if bad:
            bads.append((i, crc, src, cout, cerr, sout, serr))
            print(f'{mode} iter {i}: BAD client={crc} server={src}')
    print(f'=== {mode} ({script}) {iters} iterations: {len(bads)} flagged ===')
    print('rc histogram:', rc_hist)
    for i, crc, src, cout, cerr, sout, serr in bads[:5]:
        print(f'--- bad iter {i} client={crc} server={src} ---')
        print('CLIENT OUT:', cout.decode('utf-8','replace')[-4000:])
        print('CLIENT ERR:', cerr.decode('utf-8','replace')[-4000:])
        print('SERVER OUT:', sout.decode('utf-8','replace')[-4000:])
        print('SERVER ERR:', serr.decode('utf-8','replace')[-4000:])
    return bads

# Seed remote file for send tests from lfile.
subprocess.run(['cp', os.path.join(D, 'lfile'), os.path.join(D, '00000000000000000000.fle')], check=True)
# Remove pre-existing local output and part files; keep lfile.
for f in ['rfile', '00000000000000000000.fle.part']:
    try: os.unlink(os.path.join(D, f))
    except FileNotFoundError: pass

all_bad = []
all_bad += suite('recv4', 'trcv.lh', PORT_BASE, 50)
all_bad += suite('send3', 'tsnd.lh', PORT_BASE + 1, 50)
sys.exit(1 if all_bad else 0)
