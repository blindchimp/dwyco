// Coverage for sending file attachments through the server (not directly).
//
//   dwyco_set_setting("zap/always_server"), dwyco_make_file_zap_composition,
//   dwyco_zap_send6, dwyco_get_unfetched_messages, dwyco_fetch_server_message,
//   dwyco_new_msg2, dwyco_copy_out_file_zap2
//
// The point of this test is the server store-and-forward route for messages
// carrying attachments. To make sure the direct peer-to-peer path is never
// used:
//
//   * The sender sets "zap/always_server" to 1 before logging in and before
//     sending. send_best_way() checks that setting and goes straight to the
//     server queue (DwQSend), never creating a DirectSend/MMCall.
//   * The receiver is not running at all while the sender is sending. Its
//     account is prepared first, then the process exits; the sender sends
//     both attachments while the recipient is offline, and only after the
//     sender has finished and exited does the receiver log back in.
//   * The receiver asserts that the messages appeared in the unfetched
//     (server) queue before it fetched them. Direct messages never appear
//     there; they land in the "_inbox" tag via the direct receive path.
//
// Both a small attachment (below DirectSend::Inline_attach_size) and a large
// one (> 1MB) are sent, because the server path handles both by uploading the
// file to an xfer server and putting the attachment location in the queued
// message body.
//
// Like dwytest_attach and dwytest_msg, this binary spawns itself for each
// client phase. Unlike them, both client directories are wiped at the start
// and the accounts are created in a separate prepare phase, so each phase
// runs as an existing, already-registered account and there is no leftover
// state from a previous run.

#include <dlli.h>
#include "test_common.h"
#include "dwyco_new_msg.h"

#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <string>
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

static const char *SENDER_DIR = "/tmp/dwytest_server_attach_sender";
static const char *RECV_DIR   = "/tmp/dwytest_server_attach_recv";

static const char *SMALL_SRC = "/tmp/dwytest_server_attach_small.bin";
static const char *LARGE_SRC = "/tmp/dwytest_server_attach_large.bin";
static const char *SMALL_OUT = "/tmp/dwytest_server_attach_small_out.bin";
static const char *LARGE_OUT = "/tmp/dwytest_server_attach_large_out.bin";

static const long SMALL_SIZE = 9000;
static const long LARGE_SIZE = 1100000;

static const char TXT_SMALL[] = "dwytest server attachment small";
static const char TXT_LARGE[] = "dwytest server attachment large";

static int g_login_done;
static int g_login_failed;
static int g_send_success;
static int g_send_fail;
static char g_expected_qid[256];
static int g_expected_qid_len;

static void format_uid_hex(const char *uid, int len, char *out);

static int
send_event_matches(const char *value, int val_len)
{
    return value && val_len == g_expected_qid_len &&
        memcmp(value, g_expected_qid, (size_t)val_len) == 0;
}

static void DWYCOCALLCONV
sys_event_cb(int cmd, int ctx_id, const char *uid, int len_uid,
    const char *name, int len_name, int type, const char *value, int val_len,
    int qid, int extra_arg)
{
    (void)ctx_id; (void)uid; (void)len_uid; (void)name; (void)len_name;
    (void)type; (void)qid; (void)extra_arg;
    if (cmd == DWYCO_SE_MSG_SEND_SUCCESS) {
        if (send_event_matches(value, val_len))
            g_send_success++;
    } else if (cmd == DWYCO_SE_MSG_SEND_FAIL) {
        if (send_event_matches(value, val_len))
            g_send_fail++;
    }
}

static void DWYCOCALLCONV
login_cb(const char *str, int what)
{
    if (what == 1 || what == 2) {
        g_login_done = 1;
    } else {
        g_login_failed = 1;
        fprintf(stderr, "login failed: %s\n", str ? str : "(null)");
    }
}

static void DWYCOCALLCONV
emergency_cb(int problem, int must_exit, const char *msg)
{
    fprintf(stderr, "EMERGENCY: problem=%d must_exit=%d msg=%s\n",
        problem, must_exit, msg ? msg : "null");
}

// ===== filesystem helpers =====

static void
remove_tree(const char *path)
{
    struct stat st;
    if (lstat(path, &st) != 0)
        return;
    if (!S_ISDIR(st.st_mode)) {
        unlink(path);
        return;
    }
    DIR *d = opendir(path);
    if (d) {
        struct dirent *e;
        while ((e = readdir(d)) != NULL) {
            if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0)
                continue;
            std::string child = std::string(path) + "/" + e->d_name;
            remove_tree(child.c_str());
        }
        closedir(d);
    }
    rmdir(path);
}

static int
write_attachment(const char *path, long size, unsigned seed)
{
    FILE *f = fopen(path, "wb");
    if (!f)
        return 0;
    for (long i = 0; i < size; i++) {
        // Include zero and high bytes so text-mode mistakes show up.
        unsigned char b = (unsigned char)((i * 7 + (i / 251) + seed) & 0xff);
        if (fputc(b, f) == EOF) {
            fclose(f);
            return 0;
        }
    }
    return fclose(f) == 0;
}

static void
uid_file_path(const char *dir, char *out, size_t out_size)
{
    snprintf(out, out_size, "%s/uid.hex", dir);
}

static int
write_uid_file(const char *dir, const char *hex)
{
    char p[512];
    uid_file_path(dir, p, sizeof(p));
    FILE *f = fopen(p, "w");
    if (!f)
        return 0;
    fprintf(f, "%s\n", hex);
    return fclose(f) == 0;
}

static int
read_uid_file(const char *dir, char *out, size_t out_size)
{
    char p[512];
    uid_file_path(dir, p, sizeof(p));
    FILE *f = fopen(p, "r");
    if (!f)
        return 0;
    char line[128];
    if (!fgets(line, sizeof(line), f)) {
        fclose(f);
        return 0;
    }
    fclose(f);
    size_t n = strlen(line);
    while (n > 0 && (line[n - 1] == '\n' || line[n - 1] == '\r'))
        line[--n] = 0;
    if (n == 0 || n >= out_size)
        return 0;
    memcpy(out, line, n + 1);
    return 1;
}

static void
format_uid_hex(const char *uid, int len, char *out)
{
    static const char hexd[] = "0123456789abcdef";
    for (int i = 0; i < len; i++) {
        unsigned char c = (unsigned char)uid[i];
        out[i * 2] = hexd[c >> 4];
        out[i * 2 + 1] = hexd[c & 0xf];
    }
    out[len * 2] = 0;
}

// A 2KB chunk is sent per service pass during an attachment transfer. The
// shared service_step() treats a "spin" return of 0 as a 50ms sleep, which
// turns a 1MB transfer into ~25s. Spin promptly when the core asks for it.
static void
srv_service_step(int *elapsed_ms)
{
    int spin = 0;
    int next = dwyco_service_channels(&spin);
    if (next <= 0)
        next = 1;
    else if (next > 50)
        next = 50;
    usleep((useconds_t)next * 1000);
    if (elapsed_ms)
        *elapsed_ms += next;
}

static int
srv_wait_for(const std::function<bool()> &pred, int timeout_ms)
{
    int elapsed = 0;
    for (;;) {
        if (pred())
            return 1;
        if (elapsed >= timeout_ms)
            return 0;
        srv_service_step(&elapsed);
    }
}

// ===== client boot =====

static int
boot(const char *dir, const char *account, int force_server)
{
    char sys_dir[512], tmp_dir[512];
    snprintf(sys_dir, sizeof(sys_dir), "%s/sys", dir);
    snprintf(tmp_dir, sizeof(tmp_dir), "%s/tmp", dir);
    mkdir(dir, 0755);
    mkdir(sys_dir, 0755);
    mkdir(tmp_dir, 0755);
    install_app_files(dir);

    dwyco_set_fn_prefixes(sys_dir, dir, tmp_dir);
    dwyco_set_system_event_callback(sys_event_cb);
    dwyco_set_login_result_callback(login_cb);
    dwyco_set_emergency_callback(emergency_cb);
    dwyco_set_client_version("dwytest", 7);

    g_login_done = 0;
    g_login_failed = 0;
    if (!dwyco_init()) {
        fprintf(stderr, "dwyco_init failed for %s\n", dir);
        return 0;
    }

    if (force_server) {
        // Force every send down the server path. send_best_way() checks this
        // setting and calls send_via_server() instead of DirectSend. Setting
        // it before finish_startup also lets the login advertisement say
        // direct messages are not available.
        const char *val = "";
        int len = 0, type = 0;
        if (!dwyco_set_setting("zap/always_server", "1")) {
            fprintf(stderr, "could not set zap/always_server\n");
            return 0;
        }
        if (!dwyco_get_setting("zap/always_server", &val, &len, &type) ||
                len < 1 || val[0] != '1') {
            fprintf(stderr, "zap/always_server did not read back as 1\n");
            return 0;
        }
        printf("  zap/always_server=1 (direct send disabled)\n");
    }

    test_bootstrap_profile(account, account);
    dwyco_finish_startup();
    dwyco_set_disposition("foreground", 10);

    if (!srv_wait_for([]() { return g_login_done || g_login_failed; }, 60000)) {
        fprintf(stderr, "Login timeout for %s\n", dir);
        return 0;
    }
    if (g_login_failed || !g_login_done)
        return 0;
    return 1;
}

// ===== prepare mode =====

// Create the account (if the directory is fresh), wait for it to finish
// logging in, record its uid, and leave. A subsequent phase logs in again as
// an existing account, which avoids the first-session registration window
// that makes a brand-new account a flaky message source.
static int
prepare_main(int argc, char **argv)
{
    if (argc < 4) {
        fprintf(stderr, "usage: %s --prepare <dir> <account>\n", argv[0]);
        return 1;
    }
    const char *dir = argv[2];
    const char *account = argv[3];
    if (!boot(dir, account, 0)) {
        fprintf(stderr, "prepare boot failed for %s\n", dir);
        return 1;
    }
    const char *uid;
    int uid_len;
    dwyco_get_my_uid(&uid, &uid_len);
    if (uid_len != 10) {
        fprintf(stderr, "bad uid length %d\n", uid_len);
        dwyco_exit();
        return 1;
    }
    char hex[64];
    format_uid_hex(uid, uid_len, hex);
    if (!write_uid_file(dir, hex)) {
        fprintf(stderr, "could not write uid file for %s\n", dir);
        dwyco_exit();
        return 1;
    }
    printf("  prepared uid=%s\n", hex);
    // Give the server a moment to settle the newly-created account.
    service_ms(3000);
    dwyco_exit();
    return 0;
}

// ===== sender mode =====

static int
send_attachment(const char *dest, int dest_len, const char *text,
    const char *attach)
{
    int cid = dwyco_make_file_zap_composition(attach, (int)strlen(attach));
    if (cid <= 0) {
        fprintf(stderr, "[sender] composition failed for %s\n", attach);
        return 0;
    }
    const char *pers_id = "";
    int pers_len = 0;
    g_send_success = 0;
    g_send_fail = 0;
    g_expected_qid_len = 0;
    int rc = dwyco_zap_send6(cid, dest, dest_len, text, (int)strlen(text),
        /*no_forward*/0, /*save_sent*/0, /*defer*/0, &pers_id, &pers_len);
    if (rc != 0 && pers_id && pers_len > 0 &&
            pers_len < (int)sizeof(g_expected_qid)) {
        memcpy(g_expected_qid, pers_id, (size_t)pers_len);
        g_expected_qid[pers_len] = 0;
        g_expected_qid_len = pers_len;
    }
    if (rc == 0 || g_expected_qid_len == 0) {
        fprintf(stderr, "[sender] zap_send6 failed for '%s'\n", text);
        dwyco_delete_zap_composition(cid);
        return 0;
    }
    int got = srv_wait_for(
        []() { return g_send_success != 0 || g_send_fail != 0; }, 180000);
    dwyco_delete_zap_composition(cid);
    int ok = got && g_send_success > 0 && g_send_fail == 0;
    if (!ok) {
        // Stop the automatic outbox retry so it cannot emit a stale event
        // while a later message is in flight.
        dwyco_kill_message(g_expected_qid, g_expected_qid_len);
    }
    printf("  sent text='%s' attach=%s rc=%d confirmed=%d success=%d fail=%d ok=%d\n",
        text, attach, rc, got, g_send_success, g_send_fail, ok);
    fflush(stdout);
    return ok;
}

static int
send_main(int argc, char **argv)
{
    if (argc < 4) {
        fprintf(stderr, "usage: %s --send <sender_dir> <dest_uid_hex>\n",
            argv[0]);
        return 1;
    }
    const char *dir = argv[2];
    char dest[64];
    int dest_len = 0;
    if (!uid_from_hex(argv[3], dest, sizeof(dest), &dest_len) ||
            dest_len != 10) {
        fprintf(stderr, "[sender] bad destination uid: %s\n", argv[3]);
        return 1;
    }

    if (!boot(dir, "dwytest-server-attach-sender", 1)) {
        fprintf(stderr, "[sender] boot failed\n");
        return 1;
    }
    service_ms(2000);

    printf("  receiver online=%d (must be offline for server delivery)\n",
        dwyco_uid_online(dest, dest_len));
    fflush(stdout);

    int ok = send_attachment(dest, dest_len, TXT_SMALL, SMALL_SRC);
    if (ok) {
        service_ms(500);
        ok = send_attachment(dest, dest_len, TXT_LARGE, LARGE_SRC);
    }
    service_ms(1000);

    dwyco_exit();
    printf("  sender done ok=%d\n", ok);
    fflush(stdout);
    return ok ? 0 : 1;
}

// ===== receiver mode =====

static int
verify_attachment(const char *mid, const char *src, const char *out)
{
    unlink(out);
    int rc = dwyco_copy_out_file_zap2(mid, out);
    if (rc == 0) {
        printf("  copy_out_file_zap2 failed for %s\n", mid);
        return 0;
    }
    long src_size = 0, out_size = 0;
    unsigned long long src_h = file_hash64(src, &src_size);
    unsigned long long out_h = file_hash64(out, &out_size);
    int ok = src_h != 0 && out_h == src_h && out_size == src_size;
    printf("  attachment %s: copy_rc=%d src=%ld out=%ld match=%d\n",
        mid, rc, src_size, out_size, ok);
    fflush(stdout);
    return ok;
}

static int
recv_main(int argc, char **argv)
{
    if (argc < 4) {
        fprintf(stderr, "usage: %s --recv <recv_dir> <sender_uid_hex>\n",
            argv[0]);
        return 1;
    }
    const char *dir = argv[2];
    char sender_uid[64];
    int sender_uid_len = 0;
    if (!uid_from_hex(argv[3], sender_uid, sizeof(sender_uid),
            &sender_uid_len) || sender_uid_len != 10) {
        fprintf(stderr, "[recv] bad sender uid: %s\n", argv[3]);
        return 1;
    }

    if (!boot(dir, "dwytest-server-attach-recv", 0)) {
        fprintf(stderr, "[recv] boot failed\n");
        return 1;
    }
    service_ms(1000);

    int got_small = 0;
    int got_large = 0;
    int saw_unfetched = 0;
    int hard_fail = 0;
    int elapsed = 0;

    while (elapsed < 180000 && !(got_small && got_large) && !hard_fail) {
        // The whole point: the message must show up in the unfetched queue,
        // which is only populated from the server summary query. A direct
        // peer-to-peer message never appears here.
        DWYCO_UNFETCHED_MSG_LIST ufml = 0;
        if (dwyco_get_unfetched_messages(&ufml, 0, 0) && ufml) {
            int rows = -1, cols = -1;
            if (dwyco_list_numelems(ufml, &rows, &cols) && rows > 0) {
                if (!saw_unfetched) {
                    printf("  unfetched (server) queue has %d message(s)\n",
                        rows);
                    fflush(stdout);
                }
                saw_unfetched = 1;
            }
            dwyco_list_release(ufml);
        }

        if (dwyco_get_rescan_messages())
            dwyco_set_rescan_messages(0);
        process_remote_msgs();

        DwString ruid, txt, mid, creator;
        int zap_viewer, has_att, is_file;
        while (dwyco_new_msg2(ruid, txt, zap_viewer, mid, has_att, is_file,
                creator)) {
            char midbuf[256];
            int n = mid.length() < (int)sizeof(midbuf) - 1
                ? mid.length() : (int)sizeof(midbuf) - 1;
            memcpy(midbuf, mid.c_str(), (size_t)n);
            midbuf[n] = 0;
            printf("  received text='%s' has_att=%d is_file=%d mid=%s\n",
                txt.c_str(), has_att, is_file, midbuf);
            fflush(stdout);

            DwString expected_bin(sender_uid, sender_uid_len);
            if (ruid != expected_bin) {
                printf("  skipped message from unexpected sender\n");
                processed_msg(mid);
                continue;
            }

            if (txt.eq(TXT_SMALL) && !got_small) {
                if (!has_att || !is_file) {
                    printf("  [FAIL] small message not flagged as file att\n");
                    hard_fail = 1;
                } else if (!verify_attachment(midbuf, SMALL_SRC, SMALL_OUT)) {
                    printf("  [FAIL] small attachment did not match source\n");
                    hard_fail = 1;
                } else {
                    got_small = 1;
                }
            } else if (txt.eq(TXT_LARGE) && !got_large) {
                if (!has_att || !is_file) {
                    printf("  [FAIL] large message not flagged as file att\n");
                    hard_fail = 1;
                } else if (!verify_attachment(midbuf, LARGE_SRC, LARGE_OUT)) {
                    printf("  [FAIL] large attachment did not match source\n");
                    hard_fail = 1;
                } else {
                    got_large = 1;
                }
            }

            processed_msg(mid);
            if (got_small && got_large)
                break;
        }

        if (got_small && got_large)
            break;
        srv_service_step(&elapsed);
    }

    printf("  small=%d large=%d saw_unfetched=%d\n",
        got_small, got_large, saw_unfetched);
    dwyco_exit();

    if (hard_fail || !got_small || !got_large) {
        fprintf(stderr, "server attachment round trip failed\n");
        return 1;
    }
    if (!saw_unfetched) {
        fprintf(stderr,
            "messages were not delivered through the server unfetched queue\n");
        return 1;
    }
    printf("  Server attachment round trip OK\n");
    fflush(stdout);
    return 0;
}

// ===== coordinator =====

static int
run_phase(const char *name, char *const argv[], int wait_units)
{
    printf("--- %s ---\n", name);
    fflush(stdout);
    pid_t pid = spawn_subprocess(argv);
    if (pid < 0) {
        fprintf(stderr, "could not spawn %s\n", name);
        return -1;
    }
    int st = wait_subprocess(pid, wait_units);
    printf("--- %s exited %d ---\n", name, st);
    fflush(stdout);
    return st;
}

int
main(int argc, char **argv)
{
    setvbuf(stdout, 0, _IOLBF, 0);

    if (argc > 1 && strcmp(argv[1], "--prepare") == 0)
        return prepare_main(argc, argv);
    if (argc > 1 && strcmp(argv[1], "--send") == 0)
        return send_main(argc, argv);
    if (argc > 1 && strcmp(argv[1], "--recv") == 0)
        return recv_main(argc, argv);

    printf("Dwyco server-routed attachment test\n");

    remove_tree(SENDER_DIR);
    remove_tree(RECV_DIR);
    unlink(SMALL_SRC);
    unlink(LARGE_SRC);
    unlink(SMALL_OUT);
    unlink(LARGE_OUT);

    if (!write_attachment(SMALL_SRC, SMALL_SIZE, 0x11) ||
            !write_attachment(LARGE_SRC, LARGE_SIZE, 0x5a)) {
        fprintf(stderr, "could not write test attachments\n");
        return 1;
    }
    if (file_hash64(SMALL_SRC, NULL) == 0 ||
            file_hash64(LARGE_SRC, NULL) == 0) {
        fprintf(stderr, "could not hash test attachments\n");
        return 1;
    }

    const char *self = argv[0];

    char *prep_recv_argv[] = {
        (char *)self, (char *)"--prepare", (char *)RECV_DIR,
        (char *)"dwytest-server-attach-recv", 0
    };
    if (run_phase("prepare receiver", prep_recv_argv, 3000) != 0) {
        fprintf(stderr, "FAIL: receiver prepare failed\n");
        return 1;
    }

    char *prep_send_argv[] = {
        (char *)self, (char *)"--prepare", (char *)SENDER_DIR,
        (char *)"dwytest-server-attach-sender", 0
    };
    if (run_phase("prepare sender", prep_send_argv, 3000) != 0) {
        fprintf(stderr, "FAIL: sender prepare failed\n");
        return 1;
    }

    char recv_uid[64], sender_uid[64];
    if (!read_uid_file(RECV_DIR, recv_uid, sizeof(recv_uid)) ||
            !read_uid_file(SENDER_DIR, sender_uid, sizeof(sender_uid))) {
        fprintf(stderr, "FAIL: could not read prepared uids\n");
        return 1;
    }
    printf("  sender uid=%s\n  receiver uid=%s\n", sender_uid, recv_uid);

    // Receiver is offline here. Sender forces zap/always_server and sends
    // both attachments into the server queue.
    char *send_argv[] = {
        (char *)self, (char *)"--send", (char *)SENDER_DIR, recv_uid, 0
    };
    if (run_phase("send via server (receiver offline)", send_argv, 5000) != 0) {
        fprintf(stderr, "FAIL: sender phase failed\n");
        return 1;
    }

    // Only now does the receiver come online and pull from the server.
    char *recv_argv[] = {
        (char *)self, (char *)"--recv", (char *)RECV_DIR, sender_uid, 0
    };
    if (run_phase("receive from server", recv_argv, 5000) != 0) {
        fprintf(stderr, "FAIL: receiver phase failed\n");
        return 1;
    }

    printf("All server attachment tests passed.\n");
    return 0;
}
