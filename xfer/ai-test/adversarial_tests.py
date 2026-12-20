import os, sys, time, socket, subprocess, signal, threading, hashlib, shutil

D = os.environ.get('XFER_TEST_DIR', '/tmp/xfer-test')
VC = os.path.join(D, 'vc')
XFER = os.path.join(D, 'xfer')
KEY = os.path.join(D, 'dwyco_dh_pub.dif')
VALID_FN = '00000000000000000000.fle'
MAXFILESIZE = 300 * 1024 * 1024
REMOTE = os.path.join(D, VALID_FN)
PART = REMOTE + '.part'
LF = os.path.join(D, 'lfile')
MISSING_DIR = os.environ.get('DWYCO_XFER_MISSING_DIR') or os.path.join(D, '.xfer-missing-' + socket.gethostname())

base_port = 19200

HANDSHAKE = r'''compile(send-enc d `
	socket-send(<a> GCM-xfer-enc-ctx(<g> <d>))
')
compile(recv-dec `
	socket-recv(<a> val)
	GCM-xfer-dec-ctx(<g> <val> dval)
	return(<dval>)
')
srand(time())
UDH-init(nil)
getfile(openfile(dwyco_dh_pub.dif rb) server-pub)
lbind(m UDH-sf-material(<server-pub> k))
lbind(g GCM-open-ctx())
GCM-init-key-ctx(<g> <k> 0)
lbind(a socket(tcp any:any nil nil))
lbind(port __argv[0])
socket-connect(<a> {127.0.0.1: <port>})
socket-send(<a> <m>)
'''

def write_lh(name, body):
    p = os.path.join(D, 'case_' + name + '.lh')
    with open(p, 'w') as f:
        f.write(HANDSHAKE + body + '\n')
    return p

def enc_len(n):
    s = str(n)
    return f'{len(s):02d}{s}'

def ser_nil():
    return b'04'

def ser_str(data):
    if isinstance(data, str):
        data = data.encode()
    return b'02' + enc_len(len(data)).encode() + data

def ser_vec(elems):
    return b'09' + enc_len(len(elems)).encode() + b''.join(elems)

def ser_int(n):
    # vc_int xfer format: signed decimal with 2-digit length
    s = str(n)
    return b'01' + enc_len(len(s)).encode() + s.encode()

def md5(p):
    with open(p, 'rb') as f:
        return hashlib.md5(f.read()).hexdigest()

def crash_markers(out, err, log):
    data = b'\n'.join([out or b'', err or b'', log or b'']).decode('utf-8', 'replace').lower()
    needles = ['panic:', 'segmentation fault', 'segfault', 'aborted', 'terminate called',
               'assertion failed', 'assert(', 'bad_alloc', 'double free', 'corruption',
               'stack smashing', 'bus error', 'floating point exception']
    return [n for n in needles if n in data]

def run_raw(name, mode, action, server_dir=D, server_timeout=5, port=None):
    global base_port
    if port is None:
        port = base_port
        base_port += 1
    logp = os.path.join(server_dir, 'xfer.log')
    try:
        open(logp, 'w').close()
    except FileNotFoundError:
        pass
    sp = subprocess.Popen([XFER, server_dir, mode, str(port)], cwd=server_dir,
                          stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    time.sleep(0.15)
    client_note = ''
    try:
        client_note = action(port)
    except Exception as e:
        client_note = f'client-exception: {e!r}'
    t0 = time.time()
    try:
        sout, serr = sp.communicate(timeout=server_timeout)
        src = sp.returncode
        timed_out = False
    except subprocess.TimeoutExpired:
        sp.kill()
        sout, serr = sp.communicate()
        src = 'EXT_KILLED'
        timed_out = True
    elapsed = time.time() - t0
    log = b''
    if os.path.exists(logp):
        with open(logp, 'rb') as f:
            log = f.read()
    return {
        'name': name, 'mode': mode, 'port': port, 'src': src,
        'elapsed': elapsed, 'timed_out': timed_out,
        'sout': sout, 'serr': serr, 'log': log,
        'client_note': client_note,
    }

def run_lh(name, mode, body, server_dir=D, client_timeout=15, server_timeout=5,
           pre_setup=None, expect_log=None, expect_absent=None, port=None):
    global base_port
    if port is None:
        port = base_port
        base_port += 1
    script = write_lh(name, body)
    if pre_setup:
        pre_setup()
    logp = os.path.join(server_dir, 'xfer.log')
    try:
        open(logp, 'w').close()
    except FileNotFoundError:
        pass
    sp = subprocess.Popen([XFER, server_dir, mode, str(port)], cwd=server_dir,
                          stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    time.sleep(0.15)
    try:
        cp = subprocess.run([VC, script, str(port)], cwd=D,
                            stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                            timeout=client_timeout)
        crc, cout, cerr, ctimed = cp.returncode, cp.stdout, cp.stderr, False
    except subprocess.TimeoutExpired as e:
        crc, cout, cerr, ctimed = 'CLIENT_TIMEOUT', e.stdout or b'', e.stderr or b'', True
    try:
        sout, serr = sp.communicate(timeout=server_timeout)
        src = sp.returncode
        stimed = False
    except subprocess.TimeoutExpired:
        sp.kill()
        sout, serr = sp.communicate()
        src = 'SERVER_KILLED'
        stimed = True
    log = b''
    if os.path.exists(logp):
        with open(logp, 'rb') as f:
            log = f.read()
    res = {
        'name': name, 'mode': mode, 'port': port, 'src': src,
        'crc': crc, 'ctimed': ctimed, 'stimed': stimed,
        'sout': sout, 'serr': serr, 'cout': cout, 'cerr': cerr, 'log': log,
    }
    if expect_log is not None:
        res['expect_ok'] = expect_log.encode() in log
        res['expect_log'] = expect_log
    if expect_absent is not None:
        res['absent_ok'] = not os.path.exists(expect_absent)
        res['expect_absent'] = expect_absent
    return res

def summarize(results):
    crashes = []
    print('\n%-32s %-6s %-10s %-8s %s' % ('CASE', 'MODE', 'SERVER_RC', 'TIME', 'NOTES'))
    print('-' * 100)
    for r in results:
        notes = []
        if 'crc' in r:
            notes.append(f'client={r["crc"]}')
        if r.get('client_note'):
            notes.append(r['client_note'])
        markers = crash_markers(r.get('sout'), r.get('serr'), r.get('log'))
        if isinstance(r['src'], int) and r['src'] < 0:
            markers.append(f'SIGNAL={-r["src"]}')
        if r['src'] == 'SERVER_KILLED':
            notes.append('SERVER_EXT_TIMEOUT')
        if r['src'] == 'EXT_KILLED':
            notes.append('SERVER_EXT_KILL')
        if r.get('expect_log') and not r.get('expect_ok'):
            notes.append(f'MISSING_LOG={r["expect_log"]!r}')
        if r.get('expect_absent') and not r.get('absent_ok'):
            notes.append(f'FILE_STILL_EXISTS={os.path.basename(r["expect_absent"])}')
        if r.get('log'):
            last = r['log'].decode('utf-8', 'replace').strip().splitlines()
            if last and ('alarm' in last[-1].lower() or 'reject' in last[-1].lower() or 'bogus' in last[-1].lower() or 'bigger' in last[-1].lower() or 'fail' in last[-1].lower() or 'bogus filename' in r['log'].decode('utf-8','replace').lower()):
                notes.append('log:' + last[-1][:95])
        if markers:
            notes.append('CRASH_MARKERS=' + ','.join(markers))
            crashes.append(r)
        print('%-32s %-6s %-10s %-8.2f %s' % (
            r['name'], r['mode'], r['src'], r.get('elapsed', 0), '; '.join(notes)))
    print(f'\nTotal cases: {len(results)}, crashes: {len(crashes)}')
    for r in crashes:
        print(f'\n=== CRASH DETAIL {r["name"]} ===')
        for k in ['src', 'crc', 'port', 'log', 'sout', 'serr', 'cout', 'cerr']:
            if k in r and r[k]:
                v = r[k]
                if isinstance(v, bytes):
                    v = v.decode('utf-8', 'replace')
                print(f'{k}: {str(v)[-3000:]}')
    return crashes

def main():
    # Create a >20k file for encrypted-inner huge string test.
    bigpath = os.path.join(D, 'big25k')
    with open(bigpath, 'wb') as f:
        f.write(bytes((i * 13 + 7) & 255 for i in range(25000)))

    results = []

    # --- raw pre-handshake tests ---
    def act_close(port):
        s = socket.create_connection(('127.0.0.1', port), timeout=2)
        s.close()
        return 'connect+close'

    def act_send(data, close=True):
        def fn(port):
            s = socket.create_connection(('127.0.0.1', port), timeout=2)
            s.sendall(data)
            if close:
                s.close()
            return f'sent {len(data)} bytes'
        return fn

    def act_idle(port):
        s = socket.create_connection(('127.0.0.1', port), timeout=2)
        time.sleep(2.0)
        s.close()
        return 'idle 2s then close'

    results.append(run_raw('raw_connect_close', 'recv4', act_close))
    results.append(run_raw('raw_garbage_100', 'recv4', act_send(b'\xff' * 100)))
    results.append(run_raw('raw_garbage_64k', 'recv4', act_send(b'A' * 65536)))
    results.append(run_raw('raw_invalid_type_99', 'recv4', act_send(b'99')))
    results.append(run_raw('raw_truncated_huge_str', 'recv4', act_send(b'02' + enc_len(99999).encode() + b'1234567890')))
    results.append(run_raw('raw_huge_str_30k', 'recv4', act_send(ser_str(b'A' * 30000))))
    results.append(run_raw('raw_vec_11_nils', 'recv4', act_send(ser_vec([ser_nil()] * 11))))
    deep = ser_nil()
    for _ in range(4):
        deep = ser_vec([deep])
    results.append(run_raw('raw_deep_vec_4', 'recv4', act_send(deep)))
    results.append(run_raw('raw_nil_handshake', 'recv4', act_send(ser_nil())))
    results.append(run_raw('raw_str_handshake', 'recv4', act_send(ser_str('A'))))
    results.append(run_raw('raw_empty_vec_handshake', 'recv4', act_send(ser_vec([]))))
    results.append(run_raw('raw_vec_huge_count_hdr', 'recv4', act_send(b'09' + enc_len(99999).encode())))
    results.append(run_raw('raw_str_len_digits_99', 'recv4', act_send(b'02' + b'9912345')))
    results.append(run_raw('raw_connect_idle_2s', 'recv4', act_idle, server_timeout=5))

    # --- recv4 LH protocol cases ---
    results.append(run_lh('recv_int', 'recv4', 'send-enc(123)'))
    results.append(run_lh('recv_nil', 'recv4', 'send-enc(nil)'))
    results.append(run_lh('recv_string', 'recv4', 'send-enc(|hello|)'))
    results.append(run_lh('recv_empty_vec', 'recv4', 'send-enc(vector())'))
    results.append(run_lh('recv_short_vec_file_only', 'recv4', 'send-enc(vector(file))'))
    results.append(run_lh('recv_vec_bad_nested', 'recv4',
                          'send-enc(vector(file vector(1 2) 101 a b))'))
    results.append(run_lh('recv_bad_fn_evil', 'recv4',
                          'send-enc(vector(file vector(evil 0) 101 a b))',
                          expect_log='bogus filename'))
    results.append(run_lh('recv_bad_fn_traversal', 'recv4',
                          'send-enc(vector(file vector(../../etc/passwd 0) 101 a b))',
                          expect_log='bogus filename'))
    results.append(run_lh('recv_bad_fn_ext', 'recv4',
                          'send-enc(vector(file vector(00000000000000000000.exe 0) 101 a b))',
                          expect_log='bogus filename'))
    results.append(run_lh('recv_bad_fn_upper', 'recv4',
                          'send-enc(vector(file vector(AAAAAAAAAAAAAAAAAAAA.fle 0) 101 a b))',
                          expect_log='bogus filename'))
    results.append(run_lh('recv_negative_size', 'recv4', r'''
send-enc(vector(file vector(00000000000000000000.fle -1) 101 a b))
lbind(val recv-dec())
printl(<val>)
send-enc(nil)
''', expect_log='recv failed'))
    results.append(run_lh('recv_size10_send_extra', 'recv4', r'''
send-enc(vector(file vector(00000000000000000000.fle 10) 101 a b))
lbind(val recv-dec())
printl(<val>)
send-enc(|01234567890123456789|)
''', expect_log='recv file bigger than filesize'))
    def clean_remote():
        for f in [REMOTE, PART]:
            try: os.unlink(f)
            except FileNotFoundError: pass
    results.append(run_lh('recv_oversize_declared', 'recv4', r'''
send-enc(vector(file vector(00000000000000000000.fle 314572801) 101 a b))
lbind(val recv-dec())
printl(<val>)
send-enc(|rejectok|)
''', pre_setup=clean_remote, expect_log='rejected too big'))

    def setup_existing_final_big():
        clean_remote()
        with open(REMOTE, 'wb') as f:
            f.write(b'X' * 8192)
    results.append(run_lh('recv_existing_final_bigger', 'recv4', r'''
send-enc(vector(file vector(00000000000000000000.fle 4096) 101 a b))
''', pre_setup=setup_existing_final_big, expect_log='locked recv restart'))
    results.append(run_lh('recv_existing_part_bigger', 'recv4', r'''
send-enc(vector(file vector(00000000000000000000.fle 4096) 101 a b))
''', pre_setup=lambda: (clean_remote(), open(PART, 'wb').write(b'Y' * 8192)),
                          expect_log='part file bigger than filesize'))
    # clean after file-writing tests
    clean_remote()
    results.append(run_lh('recv_deep_encrypted', 'recv4',
                          'send-enc(vector(1 vector(2 vector(3 vector(4)))))'))
    results.append(run_lh('recv_elems11_encrypted', 'recv4',
                          'send-enc(vector(1 2 3 4 5 6 7 8 9 10 11))'))
    results.append(run_lh('recv_huge_str_encrypted', 'recv4', r'''
lbind(big contents-of(openfile(big25k rb)))
send-enc(<big>)
'''))
    results.append(run_lh('recv_raw_garbage_after_hs', 'recv4',
                          'socket-send-str(<a> |not a vc stream|)'))
    results.append(run_lh('recv_raw_int_after_hs', 'recv4',
                          'socket-send(<a> 123)'))
    results.append(run_lh('recv_raw_nil_after_hs', 'recv4',
                          'socket-send(<a> nil)'))

    # --- send3 LH protocol cases ---
    def seed_remote():
        clean_remote()
        subprocess.run(['cp', LF, REMOTE], check=True)

    results.append(run_lh('send_int', 'send3', 'send-enc(123)', pre_setup=seed_remote))
    results.append(run_lh('send_nil', 'send3', 'send-enc(nil)', pre_setup=seed_remote))
    results.append(run_lh('send_string', 'send3', 'send-enc(|hello|)', pre_setup=seed_remote))
    results.append(run_lh('send_empty_vec', 'send3', 'send-enc(vector())', pre_setup=seed_remote))
    results.append(run_lh('send_short_vec_file', 'send3', 'send-enc(vector(file))', pre_setup=seed_remote))
    results.append(run_lh('send_vec_fn_only', 'send3',
                          'send-enc(vector(00000000000000000000.fle))',
                          pre_setup=seed_remote))
    results.append(run_lh('send_vec_fn_0', 'send3', r'''
send-enc(vector(00000000000000000000.fle 0))
sleep(1)
''', pre_setup=seed_remote, expect_log='size 8192 off 0'))
    results.append(run_lh('send_vec_fn_0_a', 'send3', r'''
send-enc(vector(00000000000000000000.fle 0 a))
sleep(1)
''', pre_setup=seed_remote, expect_log='size 8192 off 0'))
    results.append(run_lh('send_bad_fn_evil', 'send3',
                          'send-enc(vector(evil 0 a b))',
                          pre_setup=seed_remote, expect_log='bogus filename'))
    results.append(run_lh('send_bad_fn_traversal', 'send3',
                          'send-enc(vector(../../etc/passwd 0 a b))',
                          pre_setup=seed_remote, expect_log='bogus filename'))
    results.append(run_lh('send_bad_fn_upper', 'send3',
                          'send-enc(vector(AAAAAAAAAAAAAAAAAAAA.fle 0 a b))',
                          pre_setup=seed_remote, expect_log='bogus filename'))
    results.append(run_lh('send_negative_offset', 'send3',
                          'send-enc(vector(00000000000000000000.fle -1 a b))',
                          pre_setup=seed_remote, expect_log='file size bogus'))
    results.append(run_lh('send_offset_beyond_eof', 'send3', r'''
send-enc(vector(00000000000000000000.fle 999999 a b))
lbind(val recv-dec())
printl(<val>)
send-enc(|fileok|)
while(t prog(
	lbind(val recv-dec())
	if(not(<val>) prog(
		send-enc(frok)
		break(1)
	))
))
''', pre_setup=seed_remote, expect_log='using size 8192 instead of 999999'))
    reset_out = os.path.join(D, 'reset_out.fle')
    def seed_remote_reset():
        seed_remote()
        if os.path.exists(reset_out):
            os.unlink(reset_out)
    r = run_lh('send_offset_beyond_eof_reset', 'send3', r'''
send-enc(vector(00000000000000000000.fle 999999 a b 1))
lbind(val recv-dec())
printl(<val>)
send-enc(|fileok|)
lbind(of openfile(reset_out.fle wb))
while(t prog(
	lbind(val recv-dec())
	if(not(<val>) prog(
		send-enc(frok)
		break(1)
	))
	fputs(<of> <val>)
))
''', pre_setup=seed_remote_reset, expect_log='offset past eof, restarting from 0')
    r['client_note'] = 'reset_file_ok' if os.path.exists(reset_out) and md5(reset_out) == md5(LF) else 'RESET_FILE_MISMATCH'
    results.append(r)
    results.append(run_lh('send_nonexistent_file', 'send3',
                          'send-enc(vector(00000000000000000000.fle 0 a b))',
                          pre_setup=clean_remote, expect_log='open read locked'))

    def clean_missing():
        shutil.rmtree(MISSING_DIR, ignore_errors=True)

    uid_hex = b'abcdefghij'.hex()
    mid_hex = b'klmnopqrst'.hex()
    marker_path = os.path.join(MISSING_DIR, mid_hex + '-' + VALID_FN)
    missing_req = f'send-enc(vector({VALID_FN} 0 abcdefghij klmnopqrst))\n'
    r = run_lh('send_missing_records_marker', 'send3', missing_req,
               pre_setup=lambda: (clean_remote(), clean_missing()),
               expect_log='missing attachment recorded')
    assert os.path.exists(marker_path), 'missing marker was not created'
    fields = open(marker_path).read().strip().split()
    assert fields[:3] == [mid_hex, VALID_FN, uid_hex], f'bad marker fields: {fields}'
    assert int(fields[3]) > 0, f'bad marker timestamp: {fields}'
    results.append(r)

    old_marker = f'{mid_hex} {VALID_FN} {uid_hex} 1234567890\n'
    with open(marker_path, 'w') as f:
        f.write(old_marker)
    r = run_lh('send_missing_marker_preserve', 'send3', missing_req,
               pre_setup=clean_remote, expect_log='open read locked')
    assert open(marker_path).read() == old_marker, 'existing marker was overwritten'
    results.append(r)

    marker_out = os.path.join(D, 'marker_out.fle')
    def setup_marker_present():
        seed_remote()
        if os.path.exists(marker_out):
            os.unlink(marker_out)
        os.makedirs(MISSING_DIR, exist_ok=True)
        with open(marker_path, 'w') as f:
            f.write(old_marker)
    r = run_lh('send_present_clears_marker', 'send3', f'''
send-enc(vector({VALID_FN} 0 abcdefghij klmnopqrst))
lbind(val recv-dec())
printl(<val>)
send-enc(|fileok|)
lbind(of openfile(marker_out.fle wb))
while(t prog(
	lbind(val recv-dec())
	if(not(<val>) prog(
		send-enc(frok)
		break(1)
	))
	fputs(<of> <val>)
))
''', pre_setup=setup_marker_present, expect_log='missing attachment cleared')
    assert not os.path.exists(marker_path), 'present attachment did not clear marker'
    assert os.path.exists(marker_out) and md5(marker_out) == md5(LF), 'marker download mismatch'
    r['client_note'] = 'marker_cleared_ok'
    results.append(r)
    clean_missing()
    clean_remote()

    def setup_sparse_too_big():
        clean_remote()
        with open(REMOTE, 'wb') as f:
            f.truncate(MAXFILESIZE + 1)
    results.append(run_lh('send_file_too_large', 'send3',
                          'send-enc(vector(00000000000000000000.fle 0 a b))',
                          pre_setup=setup_sparse_too_big, expect_log='file size bogus'))
    results.append(run_lh('send_deep_encrypted', 'send3',
                          'send-enc(vector(1 vector(2 vector(3 vector(4)))))',
                          pre_setup=seed_remote))
    results.append(run_lh('send_huge_str_encrypted', 'send3', r'''
lbind(big contents-of(openfile(big25k rb)))
send-enc(<big>)
''', pre_setup=seed_remote))

    # --- forced timeout tests in parallel (each in its own server dir/log) ---
    timeout_results = []
    recv_dir = os.path.join(D, 'timeout_recv')
    send_dir = os.path.join(D, 'timeout_send')
    for d in [recv_dir, send_dir]:
        os.makedirs(d, exist_ok=True)
        for fn in [VALID_FN, VALID_FN + '.part', 'xfer.log']:
            try: os.unlink(os.path.join(d, fn))
            except FileNotFoundError: pass

    recv_script = write_lh('timeout_recv', r'''
send-enc(vector(file vector(00000000000000000000.fle 8192) 101 a b))
lbind(val recv-dec())
printl(<val>)
send-enc(|01234567890123456789|)
sleep(75)
''')
    send_script = write_lh('timeout_send', r'''
send-enc(vector(00000000000000000000.fle 0 a b))
lbind(val recv-dec())
printl(<val>)
send-enc(|fileok|)
sleep(75)
''')
    # make 8MB remote file for send timeout
    with open(os.path.join(send_dir, VALID_FN), 'wb') as f:
        f.truncate(8 * 1024 * 1024)

    def timeout_case(name, mode, server_dir, script, port):
        sp = subprocess.Popen([XFER, server_dir, mode, str(port)], cwd=server_dir,
                              stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        time.sleep(0.15)
        cp = subprocess.Popen([VC, script, str(port)], cwd=D,
                              stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        start = time.time()
        try:
            sout, serr = sp.communicate(timeout=80)
            src = sp.returncode
            stimed = False
        except subprocess.TimeoutExpired:
            sp.kill()
            sout, serr = sp.communicate()
            src = 'SERVER_KILLED'
            stimed = True
        elapsed = time.time() - start
        if cp.poll() is None:
            cp.terminate()
            try:
                cout, cerr = cp.communicate(timeout=5)
            except subprocess.TimeoutExpired:
                cp.kill()
                cout, cerr = cp.communicate()
        else:
            cout, cerr = cp.communicate()
        logp = os.path.join(server_dir, 'xfer.log')
        log = open(logp, 'rb').read() if os.path.exists(logp) else b''
        return {
            'name': name, 'mode': mode, 'port': port, 'src': src,
            'elapsed': elapsed, 'stimed': stimed,
            'sout': sout, 'serr': serr, 'cout': cout, 'cerr': cerr,
            'log': log, 'crc': cp.returncode,
            'expect_log': 'alarm', 'expect_ok': b'alarm' in log,
        }

    tthreads = []
    for args in [
        ('recv_forced_timeout_60s', 'recv4', recv_dir, recv_script, base_port + 20),
        ('send_forced_timeout_60s', 'send3', send_dir, send_script, base_port + 21),
    ]:
        t = threading.Thread(target=lambda a=args: timeout_results.append(timeout_case(*a)))
        t.start()
        tthreads.append(t)
    for t in tthreads:
        t.join()
    results.extend(timeout_results)

    crashes = summarize(results)
    # Also save full results for inspection.
    with open(os.path.join(D, 'adversarial_results.txt'), 'w') as f:
        for r in results:
            f.write(f"=== {r['name']} mode={r['mode']} src={r['src']} crc={r.get('crc')} elapsed={r.get('elapsed')} ===\n")
            for k in ['expect_ok', 'expect_log', 'absent_ok', 'timed_out', 'stimed']:
                if k in r:
                    f.write(f"{k}: {r[k]}\n")
            if r.get('client_note'):
                f.write(f"client_note: {r['client_note']}\n")
            if r.get('log'):
                f.write('LOG:\n' + r['log'].decode('utf-8', 'replace') + '\n')
            if r.get('serr'):
                f.write('SERVER_STDERR:\n' + r['serr'].decode('utf-8', 'replace') + '\n')
            if r.get('sout'):
                f.write('SERVER_STDOUT:\n' + r['sout'].decode('utf-8', 'replace') + '\n')
    sys.exit(1 if crashes else 0)

if __name__ == '__main__':
    main()
