import os, sys, socket, subprocess
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import adversarial_tests as A

D = A.D
VALID_FN = A.VALID_FN
REMOTE = A.REMOTE
PART = A.PART
LF = A.LF

def clean_remote():
    for f in [REMOTE, PART]:
        try: os.unlink(f)
        except FileNotFoundError: pass

def seed_remote():
    clean_remote()
    subprocess.run(['cp', LF, REMOTE], check=True)

results = []

def act_send(data):
    def fn(port):
        s = socket.create_connection(('127.0.0.1', port), timeout=2)
        s.sendall(data)
        s.close()
        return f'sent {len(data)} bytes'
    return fn

# Malformed handshake objects that pass serialization.
results.append(A.run_raw('raw_int_handshake', 'recv4', act_send(A.ser_int(5))))
results.append(A.run_raw('raw_vec_1nil_handshake', 'recv4', act_send(A.ser_vec([A.ser_nil()]))))
results.append(A.run_raw('raw_vec_2int_handshake', 'recv4', act_send(A.ser_vec([A.ser_int(1), A.ser_int(2)]))))
results.append(A.run_raw('raw_vec_2str_handshake', 'recv4', act_send(A.ser_vec([A.ser_str('A'*32), A.ser_str('B'*32)]))))
results.append(A.run_raw('raw_vec_2nil_handshake', 'recv4', act_send(A.ser_vec([A.ser_nil(), A.ser_nil()]))))
results.append(A.run_raw('raw_empty_str_handshake', 'recv4', act_send(A.ser_str(''))))

# Malformed recv4 response shapes.
results.append(A.run_lh('recv_resp_file_nil', 'recv4',
                        'send-enc(vector(file nil 101 a b))',
                        pre_setup=clean_remote))
results.append(A.run_lh('recv_resp_file_int', 'recv4',
                        'send-enc(vector(file 123 101 a b))',
                        pre_setup=clean_remote))
results.append(A.run_lh('recv_resp_file_str', 'recv4',
                        'send-enc(vector(file |abc| 101 a b))',
                        pre_setup=clean_remote))
results.append(A.run_lh('recv_resp_missing_size', 'recv4',
                        'send-enc(vector(file vector(00000000000000000000.fle) 101 a b))\nsleep(1)',
                        pre_setup=clean_remote))
results.append(A.run_lh('recv_resp_missing_uid_mid', 'recv4',
                        'send-enc(vector(file vector(00000000000000000000.fle 0)))',
                        pre_setup=clean_remote, expect_log='recv failed'))
results.append(A.run_lh('recv_resp_file_nested_int', 'recv4',
                        'send-enc(vector(file vector(00000000000000000000.fle 100) 101 a b))',
                        pre_setup=clean_remote))
results.append(A.run_lh('recv_resp_empty_nested_vec', 'recv4',
                        'send-enc(vector(file vector() 101 a b))',
                        pre_setup=clean_remote, expect_log='bogus filename2'))
results.append(A.run_lh('recv_vec_wrong_first', 'recv4',
                        'send-enc(vector(nope vector(00000000000000000000.fle 0) 101 a b))',
                        pre_setup=clean_remote))

# Malformed send3 request shapes.
results.append(A.run_lh('send_vec_offset_str', 'send3',
                        'send-enc(vector(00000000000000000000.fle |0| a b))',
                        pre_setup=seed_remote))
results.append(A.run_lh('send_vec_filename_int', 'send3',
                        'send-enc(vector(123 0 a b))',
                        pre_setup=seed_remote))
results.append(A.run_lh('send_vec_filename_vec', 'send3',
                        'send-enc(vector(vector(1) 0 a b))',
                        pre_setup=seed_remote))
results.append(A.run_lh('send_vec_extra_fields', 'send3', r'''
send-enc(vector(00000000000000000000.fle 0 a b c d e))
sleep(1)
''', pre_setup=seed_remote, expect_log='size 8192 off 0'))

# clean resulting server files
clean_remote()

crashes = A.summarize(results)

# Print crash-looking "user panic" details separately from process-signal crashes.
panics = [r for r in results if b'runtime error' in (r.get('serr') or b'') or b'user panic' in (r.get('log') or b'')]
print(f'\nRuntime-error/user-panic cases: {len(panics)}')
for r in panics:
    print(f"  {r['name']}: src={r['src']} log={r.get('log', b'').decode('utf-8','replace').strip()} stderr={(r.get('serr') or b'').decode('utf-8','replace').strip()}")

with open(os.path.join(D, 'adversarial_extra_results.txt'), 'w') as f:
    for r in results:
        f.write(f"=== {r['name']} mode={r['mode']} src={r['src']} crc={r.get('crc')} ===\n")
        for k in ['expect_ok', 'expect_log']:
            if k in r:
                f.write(f"{k}: {r[k]}\n")
        if r.get('log'):
            f.write('LOG:\n' + r['log'].decode('utf-8', 'replace') + '\n')
        if r.get('serr'):
            f.write('SERVER_STDERR:\n' + r['serr'].decode('utf-8', 'replace') + '\n')
