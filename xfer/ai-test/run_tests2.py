import os, subprocess, time, sys, hashlib

D = os.environ.get('XFER_TEST_DIR', '/tmp/xfer-test')
XFER = os.path.join(D, 'xfer')
VC = os.path.join(D, 'vc')
PORT_BASE = 19020

def md5(p):
    with open(p, 'rb') as f:
        return hashlib.md5(f.read()).hexdigest()

def warn_text(data):
    if not data:
        return False
    s = data.decode('utf-8', 'replace').lower()
    needles = ['panic', 'runtime error', 'segmentation fault', 'segfault', 'aborted', 'assertion', 'core dumped', 'fatal', 'terminate called']
    return any(n in s for n in needles)

def one(mode, script, port, timeout=30):
    sp = subprocess.Popen([XFER, D, mode, str(port)], cwd=D,
                          stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    time.sleep(0.15)
    try:
        cp = subprocess.run([VC, script, str(port)], cwd=D,
                            stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                            timeout=timeout)
        crc, cout, cerr, ctimeout = cp.returncode, cp.stdout, cp.stderr, False
    except subprocess.TimeoutExpired as e:
        crc, cout, cerr, ctimeout = 'TIMEOUT', e.stdout or b'', e.stderr or b'', True
    try:
        sout, serr = sp.communicate(timeout=5)
        src, stimeout = sp.returncode, False
    except subprocess.TimeoutExpired:
        sp.kill()
        sout, serr = sp.communicate()
        src, stimeout = 'KILLED', True
    bad = (crc != 0 or src != 0 or ctimeout or stimeout or
           warn_text(cout) or warn_text(cerr) or warn_text(sout) or warn_text(serr))
    return bad, crc, src, cout, cerr, sout, serr

def suite(mode, script, port, iters):
    bads = []
    hist = {}
    for i in range(iters):
        bad, crc, src, cout, cerr, sout, serr = one(mode, script, port)
        hist[(crc, src)] = hist.get((crc, src), 0) + 1
        if bad:
            bads.append((i, crc, src, cout, cerr, sout, serr))
            print(f'{mode} iter {i}: BAD client={crc} server={src}')
    print(f'=== {mode} ({script}) {iters} iterations: {len(bads)} flagged, rc={hist} ===')
    for i, crc, src, cout, cerr, sout, serr in bads[:5]:
        print(f'--- bad iter {i} client={crc} server={src} ---')
        print('CLIENT OUT:', cout.decode('utf-8','replace')[-4000:])
        print('CLIENT ERR:', cerr.decode('utf-8','replace')[-4000:])
        print('SERVER OUT:', sout.decode('utf-8','replace')[-4000:])
        print('SERVER ERR:', serr.decode('utf-8','replace')[-4000:])
    return bads

lf = os.path.join(D, 'lfile')
remote = os.path.join(D, '00000000000000000000.fle')
part = remote + '.part'
rfile = os.path.join(D, 'rfile')

# Start recv clean, so actual upload/resume is exercised.
for f in [remote, part, rfile, os.path.join(D, 'xfer.log')]:
    try: os.unlink(f)
    except FileNotFoundError: pass

recv_bad = suite('recv4', 'trcv.lh', PORT_BASE, 80)
print('recv final remote exists:', os.path.exists(remote), 'part exists:', os.path.exists(part))
if os.path.exists(remote):
    print('recv md5 match:', md5(remote) == md5(lf), md5(remote), md5(lf))
else:
    print('recv md5 match: MISSING')
    recv_bad.append(('missing', None, None, b'', b'', b'', b''))

# Start send with known remote file, clean local output.
subprocess.run(['cp', lf, remote], check=True)
for f in [rfile]:
    try: os.unlink(f)
    except FileNotFoundError: pass
send_bad = suite('send3', 'tsnd.lh', PORT_BASE + 1, 80)
print('send final rfile exists:', os.path.exists(rfile))
if os.path.exists(rfile):
    print('send md5 match:', md5(rfile) == md5(lf), md5(rfile), md5(lf))
else:
    print('send md5 match: MISSING')
    send_bad.append(('missing', None, None, b'', b'', b'', b''))

# Also run a few alternating fresh-download iterations for send.
send_bad2 = []
for i in range(20):
    try: os.unlink(rfile)
    except FileNotFoundError: pass
    bad, crc, src, cout, cerr, sout, serr = one('send3', 'tsnd.lh', PORT_BASE + 2)
    if bad:
        send_bad2.append((i, crc, src, cout, cerr, sout, serr))
        print(f'send-fresh iter {i}: BAD client={crc} server={src}')
print(f'=== send3 fresh rfile 20 iterations: {len(send_bad2)} flagged ===')
print('send fresh final md5 match:', os.path.exists(rfile) and md5(rfile) == md5(lf))

sys.exit(1 if (recv_bad or send_bad or send_bad2) else 0)
