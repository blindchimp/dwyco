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
#include <set>
#include <signal.h>
#include <sstream>
#include <string>
#include <vector>
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

static const char *SENDER_DIR = "/tmp/dwytest_server_attach_sender";
static const char *RECV_DIR   = "/tmp/dwytest_server_attach_recv";

static const char *SMALL_SRC = "/tmp/dwytest_server_attach_small.bin";
static const char *LARGE_SRC = "/tmp/dwytest_server_attach_large.bin";
static const char *SMALL_OUT = "/tmp/dwytest_server_attach_small_out.bin";
static const char *LARGE_OUT = "/tmp/dwytest_server_attach_large_out.bin";
static const char *PARTIAL_SRC = "/tmp/dwytest_server_attach_partial.bin";
static const char *PARTIAL_OUT = "/tmp/dwytest_server_attach_partial_out.bin";
static const char *TAIL_SRC = "/tmp/dwytest_server_attach_tail.bin";
static const char *TAIL_OUT = "/tmp/dwytest_server_attach_tail_out.bin";
static const char *BIG_SRC = "/tmp/dwytest_server_attach_big.bin";
static const char *BIG_OUT = "/tmp/dwytest_server_attach_big_out.bin";

static const long SMALL_SIZE = 9000;
static const long LARGE_SIZE = 1100000;
static const long PARTIAL_SIZE = 400000;
static const long INTERRUPT_BYTES = 16384;
static const long OVERSIZE_PAD = 4096;
static const int TAIL_GARBAGE = 7;

static const char TXT_SMALL[] = "dwytest server attachment small";
static const char TXT_LARGE[] = "dwytest server attachment large";
static const char TXT_PARTIAL[] = "dwytest server attachment partial resume";
static const char TXT_TAIL[] = "dwytest corrupt partial tail";
static const char TXT_BIG[] = "dwytest oversize partial restart";
static const char TXT_DUP[] = "dwytest duplicate queued store";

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

static int
append_random_bytes(const char *path, int count, unsigned seed)
{
    FILE *f = fopen(path, "ab");
    if (!f)
        return 0;
    for (int i = 0; i < count; i++) {
        unsigned b = (seed + (unsigned)i * 131 + (unsigned)(i * i) * 7) & 0xff;
        if (fputc((int)b, f) == EOF) {
            fclose(f);
            return 0;
        }
    }
    return fclose(f) == 0;
}

static int
pad_file(const char *path, long target_size)
{
    FILE *f = fopen(path, "r+b");
    if (!f)
        return 0;
    int ok = ftruncate(fileno(f), (off_t)target_size) == 0;
    return fclose(f) == 0 && ok;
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

static int
send_one_main(int argc, char **argv)
{
    if (argc < 6) {
        fprintf(stderr,
            "usage: %s --send-one <sender_dir> <dest_uid_hex> <src> <text>\n",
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
    int ok = send_attachment(dest, dest_len, argv[5], argv[4]);
    service_ms(1000);
    dwyco_exit();
    printf("  sender done ok=%d\n", ok);
    fflush(stdout);
    return ok ? 0 : 1;
}

static int
resume_send_main(int argc, char **argv)
{
    if (argc < 4) {
        fprintf(stderr, "usage: %s --resume-send <sender_dir> <qid>\n",
            argv[0]);
        return 1;
    }
    const char *dir = argv[2];
    const char *qid = argv[3];
    g_send_success = 0;
    g_send_fail = 0;
    g_expected_qid_len = (int)strlen(qid);
    if (g_expected_qid_len <= 0 ||
            g_expected_qid_len >= (int)sizeof(g_expected_qid)) {
        fprintf(stderr, "[sender] bad qid\n");
        return 1;
    }
    memcpy(g_expected_qid, qid, (size_t)g_expected_qid_len + 1);
    if (!boot(dir, "dwytest-server-attach-sender", 1)) {
        fprintf(stderr, "[sender] resume boot failed\n");
        return 1;
    }
    int got = srv_wait_for(
        []() { return g_send_success != 0 || g_send_fail != 0; }, 180000);
    int ok = got && g_send_success > 0 && g_send_fail == 0;
    printf("  resumed qid=%s confirmed=%d success=%d fail=%d ok=%d\n",
        qid, got, g_send_success, g_send_fail, ok);
    fflush(stdout);
    dwyco_exit();
    return ok ? 0 : 1;
}

static int
read_file_bytes(const char *path, std::string *out)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return 0;
    char buf[4096];
    size_t n;
    out->clear();
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0)
        out->append(buf, n);
    return fclose(f) == 0 && !out->empty();
}

static int
write_file_bytes(const char *path, const std::string &data)
{
    FILE *f = fopen(path, "wb");
    if (!f)
        return 0;
    int ok = fwrite(data.data(), 1, data.size(), f) == data.size();
    return fclose(f) == 0 && ok;
}

static int
dup_store_main(int argc, char **argv)
{
    if (argc < 5) {
        fprintf(stderr,
            "usage: %s --dup-store <sender_dir> <dest_uid_hex> <text>\n",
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
    const char *text = argv[4];
    if (!boot(dir, "dwytest-server-attach-sender", 1)) {
        fprintf(stderr, "[sender] dup-store boot failed\n");
        return 1;
    }
    int cid = dwyco_make_zap_composition(0);
    if (cid <= 0) {
        fprintf(stderr, "[sender] dup-store composition failed\n");
        dwyco_exit();
        return 1;
    }
    const char *pers_id = "";
    int pers_len = 0;
    g_send_success = 0;
    g_send_fail = 0;
    g_expected_qid_len = 0;
    int rc = dwyco_zap_send6(cid, dest, dest_len, text, (int)strlen(text),
        0, 0, /*defer*/0, &pers_id, &pers_len);
    if (rc == 0 || pers_len <= 0 || !pers_id ||
            pers_len >= (int)sizeof(g_expected_qid)) {
        fprintf(stderr, "[sender] dup-store zap_send6 failed\n");
        dwyco_delete_zap_composition(cid);
        dwyco_exit();
        return 1;
    }
    memcpy(g_expected_qid, pers_id, (size_t)pers_len);
    g_expected_qid[pers_len] = 0;
    g_expected_qid_len = pers_len;
    dwyco_delete_zap_composition(cid);
    std::string qfn = g_expected_qid;
    printf("  queued message qid=%s\n", qfn.c_str());
    fflush(stdout);
    std::string inprogress_file =
        std::string(dir) + "/inprogress/" + qfn;
    std::string outbox_file = std::string(dir) + "/outbox/" + qfn;
    std::string backup;
    if (!read_file_bytes(inprogress_file.c_str(), &backup)) {
        fprintf(stderr, "[sender] could not read queued message %s\n",
            inprogress_file.c_str());
        dwyco_exit();
        return 1;
    }
    int first = srv_wait_for(
        []() { return g_send_success != 0 || g_send_fail != 0; }, 60000);
    int first_fail = g_send_fail;
    printf("  first store confirmed=%d success=%d fail=%d\n",
        first, g_send_success, first_fail);
    fflush(stdout);
    service_ms(500);
    if (!write_file_bytes(outbox_file.c_str(), backup)) {
        fprintf(stderr, "[sender] could not restore queued message %s\n",
            outbox_file.c_str());
        dwyco_exit();
        return 1;
    }
    g_send_success = 0;
    g_send_fail = 0;
    int second = srv_wait_for(
        []() { return g_send_success != 0 || g_send_fail != 0; }, 60000);
    int ok = rc != 0 && first && first_fail == 0 && second &&
        g_send_success == 1 && g_send_fail == 0;
    printf("  replayed store qid=%s confirmed=%d success=%d fail=%d ok=%d\n",
        qfn.c_str(), second, g_send_success, g_send_fail, ok);
    fflush(stdout);
    dwyco_exit();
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

struct expected_att {
    const char *text;
    const char *src;
    const char *out;
    int got;
};

static int
all_expected_got(const std::vector<expected_att> &exp)
{
    for (size_t i = 0; i < exp.size(); i++) {
        if (!exp[i].got)
            return 0;
    }
    return 1;
}

static int
run_recv_expect(const char *dir, const char *sender_uid_hex,
    std::vector<expected_att> &exp)
{
    char sender_uid[64];
    int sender_uid_len = 0;
    if (!uid_from_hex(sender_uid_hex, sender_uid, sizeof(sender_uid),
            &sender_uid_len) || sender_uid_len != 10) {
        fprintf(stderr, "[recv] bad sender uid: %s\n", sender_uid_hex);
        return 1;
    }

    if (!boot(dir, "dwytest-server-attach-recv", 0)) {
        fprintf(stderr, "[recv] boot failed\n");
        return 1;
    }
    service_ms(1000);

    int saw_unfetched = 0;
    int hard_fail = 0;
    int elapsed = 0;

    while (elapsed < 180000 && !all_expected_got(exp) && !hard_fail) {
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

            for (size_t i = 0; i < exp.size(); i++) {
                if (!txt.eq(exp[i].text) || exp[i].got)
                    continue;
                if (!has_att || !is_file) {
                    printf("  [FAIL] message '%s' not flagged as file att\n",
                        exp[i].text);
                    hard_fail = 1;
                } else if (!verify_attachment(midbuf, exp[i].src, exp[i].out)) {
                    printf("  [FAIL] attachment for '%s' did not match source\n",
                        exp[i].text);
                    hard_fail = 1;
                } else {
                    exp[i].got = 1;
                }
                break;
            }

            processed_msg(mid);
            if (all_expected_got(exp))
                break;
        }

        if (all_expected_got(exp))
            break;
        srv_service_step(&elapsed);
    }

    for (size_t i = 0; i < exp.size(); i++) {
        printf("  '%s'=%d", exp[i].text, exp[i].got);
    }
    printf(" saw_unfetched=%d\n", saw_unfetched);
    fflush(stdout);
    dwyco_exit();

    if (hard_fail || !all_expected_got(exp)) {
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

static int
recv_main(int argc, char **argv)
{
    if (argc < 4) {
        fprintf(stderr, "usage: %s --recv <recv_dir> <sender_uid_hex>\n",
            argv[0]);
        return 1;
    }
    std::vector<expected_att> exp;
    if (strcmp(argv[1], "--recv") == 0) {
        expected_att a = { TXT_SMALL, SMALL_SRC, SMALL_OUT, 0 };
        expected_att b = { TXT_LARGE, LARGE_SRC, LARGE_OUT, 0 };
        exp.push_back(a);
        exp.push_back(b);
    } else {
        if (argc < 7 || (argc - 4) % 3 != 0) {
            fprintf(stderr,
                "usage: %s --recv-expect <recv_dir> <sender_uid_hex> "
                "<text> <src> <out> ...\n", argv[0]);
            return 1;
        }
        for (int i = 4; i + 2 < argc; i += 3) {
            expected_att a = { argv[i], argv[i + 1], argv[i + 2], 0 };
            exp.push_back(a);
        }
    }
    return run_recv_expect(argv[2], argv[3], exp);
}

static int g_dl_what = -1;

static void DWYCOCALLCONV
download_check_cb(int id, int what, const char *msgid, void *mdc_arg1)
{
    (void)id; (void)msgid; (void)mdc_arg1;
    if (what == DWYCO_MSG_DOWNLOAD_FETCHING_ATTACHMENT)
        return;
    g_dl_what = what;
}

static int
recv_download_check_main(int argc, char **argv)
{
    if (argc < 5) {
        fprintf(stderr,
            "usage: %s --recv-download-check <recv_dir> "
            "<expected_what> <expected_inbox_rows>\n", argv[0]);
        return 1;
    }
    const char *dir = argv[2];
    int expected_what = atoi(argv[3]);
    int expected_inbox = atoi(argv[4]);
    if (!boot(dir, "dwytest-server-attach-recv", 0)) {
        fprintf(stderr, "[recv] download check boot failed\n");
        return 1;
    }
    g_dl_what = -1;
    std::string mid;
    int got_mid = srv_wait_for([&]() {
        DWYCO_UNFETCHED_MSG_LIST ufml = 0;
        if (!dwyco_get_unfetched_messages(&ufml, 0, 0) || !ufml)
            return false;
        int rows = -1, cols = -1;
        if (dwyco_list_numelems(ufml, &rows, &cols) && rows > 0) {
            const char *v = 0;
            int len = 0, type = 0;
            if (dwyco_list_get(ufml, 0, DWYCO_QMS_ID, &v, &len, &type) &&
                    v && len > 0) {
                mid.assign(v, (size_t)len);
                while (!mid.empty() && mid[mid.size() - 1] == 0)
                    mid.erase(mid.size() - 1);
            }
        }
        dwyco_list_release(ufml);
        return !mid.empty();
    }, 60000);
    if (!got_mid) {
        fprintf(stderr, "[recv] no unfetched message for download check\n");
        dwyco_exit();
        return 1;
    }
    if (!dwyco_fetch_server_message(mid.c_str(), download_check_cb, 0, 0, 0)) {
        fprintf(stderr, "[recv] fetch_server_message failed\n");
        dwyco_exit();
        return 1;
    }
    srv_wait_for([]() { return g_dl_what != -1; }, 180000);
    int inbox_rows = 0;
    DWYCO_LIST idx = 0;
    if (dwyco_get_tagged_idx(&idx, "_inbox", 0) && idx) {
        int rows = -1, cols = -1;
        if (dwyco_list_numelems(idx, &rows, &cols) && rows > 0)
            inbox_rows = rows;
        dwyco_list_release(idx);
    }
    int ok = g_dl_what == expected_what && inbox_rows == expected_inbox;
    printf("  download check mid=%s what=%d want=%d inbox=%d want=%d ok=%d\n",
        mid.c_str(), g_dl_what, expected_what, inbox_rows, expected_inbox, ok);
    fflush(stdout);
    dwyco_exit();
    return ok ? 0 : 1;
}

static int
recv_dup_check_main(int argc, char **argv)
{
    if (argc < 5) {
        fprintf(stderr,
            "usage: %s --recv-dup-check <recv_dir> <sender_uid_hex> <text>\n",
            argv[0]);
        return 1;
    }
    const char *dir = argv[2];
    const char *expected_text = argv[4];
    char sender_uid[64];
    int sender_uid_len = 0;
    if (!uid_from_hex(argv[3], sender_uid, sizeof(sender_uid),
            &sender_uid_len) || sender_uid_len != 10) {
        fprintf(stderr, "[recv] bad sender uid: %s\n", argv[3]);
        return 1;
    }
    if (!boot(dir, "dwytest-server-attach-recv", 0)) {
        fprintf(stderr, "[recv] dup check boot failed\n");
        return 1;
    }
    int max_unfetched = 0;
    int delivered = 0;
    int ok = 1;
    int elapsed = 0;
    while (elapsed < 30000) {
        DWYCO_UNFETCHED_MSG_LIST ufml = 0;
        if (dwyco_get_unfetched_messages(&ufml, 0, 0) && ufml) {
            int rows = -1, cols = -1;
            if (dwyco_list_numelems(ufml, &rows, &cols) && rows > max_unfetched)
                max_unfetched = rows;
            dwyco_list_release(ufml);
        }
        if (dwyco_get_rescan_messages())
            dwyco_set_rescan_messages(0);
        process_remote_msgs();

        DwString ruid, txt, mid, creator;
        int zap_viewer, has_att, is_file;
        while (dwyco_new_msg2(ruid, txt, zap_viewer, mid, has_att, is_file,
                creator)) {
            DwString expected_bin(sender_uid, sender_uid_len);
            if (ruid == expected_bin && txt.eq(expected_text)) {
                delivered++;
                if (has_att || is_file)
                    ok = 0;
            } else {
                ok = 0;
            }
            processed_msg(mid);
        }
        srv_service_step(&elapsed);
    }
    int passes = ok && max_unfetched == 1 && delivered == 1;
    printf("  duplicate store check: max_unfetched=%d delivered=%d ok=%d\n",
        max_unfetched, delivered, passes);
    fflush(stdout);
    dwyco_exit();
    return passes ? 0 : 1;
}

// ===== coordinator =====

static long
path_size(const char *path)
{
    struct stat st;
    if (stat(path, &st) != 0 || !S_ISREG(st.st_mode))
        return -1;
    return (long)st.st_size;
}

static std::string
xfer_log_path(const char *xfer_dir)
{
    return std::string(xfer_dir) + "/xfer.log";
}

static long
log_size(const char *xfer_dir)
{
    long sz = path_size(xfer_log_path(xfer_dir).c_str());
    return sz < 0 ? 0 : sz;
}

static std::string
detect_xfer_dir()
{
    const char *env = getenv("DWYTEST_XFER_DIR");
    if (env && *env)
        return env;
    static const char *candidates[] = {
        "/tmp/MSGS",
        "/home/dwight/local/db/MSGS",
        "/home/dwight/oldlocal/cdcserv2-prod/db/MSGS",
        0
    };
    std::string best;
    time_t best_mtime = 0;
    for (int i = 0; candidates[i]; i++) {
        std::string dir = candidates[i];
        if (access(dir.c_str(), W_OK) != 0)
            continue;
        std::string log = xfer_log_path(dir.c_str());
        struct stat st;
        if (stat(log.c_str(), &st) != 0 || !S_ISREG(st.st_mode))
            continue;
        if (st.st_mtime >= best_mtime) {
            best_mtime = st.st_mtime;
            best = dir;
        }
    }
    return best.empty() ? "/tmp/MSGS" : best;
}

static std::string
read_log_since(const char *xfer_dir, long offset)
{
    std::string path = xfer_log_path(xfer_dir);
    FILE *f = fopen(path.c_str(), "rb");
    if (!f)
        return "";
    if (fseek(f, offset, SEEK_SET) != 0) {
        fclose(f);
        return "";
    }
    std::string out;
    char buf[4096];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0)
        out.append(buf, n);
    fclose(f);
    return out;
}

static int
log_line_contains(const std::string &log, const std::string &fn,
    const std::string &needle)
{
    std::string key = fn + " " + needle;
    std::istringstream iss(log);
    std::string line;
    while (std::getline(iss, line)) {
        if (line.find(key) != std::string::npos)
            return 1;
    }
    return 0;
}

static int
log_line_long_after(const std::string &log, const std::string &fn,
    const std::string &needle, long *value_out, int require_positive)
{
    std::string key = fn + " " + needle;
    std::istringstream iss(log);
    std::string line;
    int found = 0;
    while (std::getline(iss, line)) {
        size_t pos = line.find(key);
        if (pos == std::string::npos)
            continue;
        const char *p = line.c_str() + pos + key.length();
        char *end = 0;
        long v = strtol(p, &end, 10);
        if (end == p)
            continue;
        if (require_positive && v <= 0)
            continue;
        *value_out = v;
        found = 1;
        if (require_positive)
            break;
    }
    return found;
}

static int
log_max_send_offset(const std::string &log, const std::string &fn,
    long *off_out)
{
    std::string key = fn + " size ";
    std::istringstream iss(log);
    std::string line;
    int found = 0;
    long best = -1;
    while (std::getline(iss, line)) {
        size_t pos = line.find(key);
        if (pos == std::string::npos)
            continue;
        const char *p = line.c_str() + pos + key.length();
        char *end = 0;
        strtol(p, &end, 10);
        if (end == p)
            continue;
        const char *offp = strstr(end, " off ");
        if (!offp)
            continue;
        offp += 5;
        long off = strtol(offp, &end, 10);
        if (end == offp)
            continue;
        if (off > best) {
            best = off;
            found = 1;
        }
    }
    if (found)
        *off_out = best;
    return found;
}

static int
log_send_size(const std::string &log, const std::string &fn, long *size_out)
{
    std::string key = fn + " size ";
    std::istringstream iss(log);
    std::string line;
    while (std::getline(iss, line)) {
        size_t pos = line.find(key);
        if (pos == std::string::npos)
            continue;
        const char *p = line.c_str() + pos + key.length();
        char *end = 0;
        long sz = strtol(p, &end, 10);
        if (end != p && sz > 0) {
            *size_out = sz;
            return 1;
        }
    }
    return 0;
}

static void
collect_names(const char *dir, const char *suffix, std::set<std::string> *out)
{
    DIR *d = opendir(dir);
    if (!d)
        return;
    size_t sl = suffix ? strlen(suffix) : 0;
    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        std::string name(e->d_name);
        if (sl > 0) {
            if (name.size() < sl ||
                    name.compare(name.size() - sl, sl, suffix) != 0)
                continue;
        }
        out->insert(name);
    }
    closedir(d);
}

static int
find_new_grown_file(const char *dir, const char *suffix,
    const std::set<std::string> &known, long min_size,
    std::string *name_out, long *size_out)
{
    DIR *d = opendir(dir);
    if (!d)
        return 0;
    size_t sl = suffix ? strlen(suffix) : 0;
    long best = -1;
    std::string best_name;
    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        std::string name(e->d_name);
        if (sl > 0) {
            if (name.size() < sl ||
                    name.compare(name.size() - sl, sl, suffix) != 0)
                continue;
        }
        if (known.count(name))
            continue;
        std::string full = std::string(dir) + "/" + name;
        long sz = path_size(full.c_str());
        if (sz >= min_size && sz > best) {
            best = sz;
            best_name = name;
        }
    }
    closedir(d);
    if (best < 0)
        return 0;
    *name_out = best_name;
    *size_out = best;
    return 1;
}

static int
spawn_until_partial(const char *name, char *const argv[],
    const char *watch_dir, const char *suffix,
    const std::set<std::string> &known, long interrupt_bytes,
    int timeout_ms, std::string *file_out, long *size_out)
{
    printf("--- %s (interrupt at %ld bytes) ---\n", name, interrupt_bytes);
    fflush(stdout);
    pid_t pid = spawn_subprocess(argv);
    if (pid < 0)
        return 0;
    int elapsed = 0;
    int ok = 0;
    while (elapsed < timeout_ms) {
        int status = 0;
        pid_t r = waitpid(pid, &status, WNOHANG);
        if (r == pid) {
            fprintf(stderr,
                "%s exited before reaching %ld bytes in %s (status=%d)\n",
                name, interrupt_bytes, watch_dir,
                WIFEXITED(status) ? WEXITSTATUS(status)
                                  : 128 + WTERMSIG(status));
            return 0;
        }
        std::string fn;
        long sz = 0;
        if (find_new_grown_file(watch_dir, suffix, known, interrupt_bytes,
                &fn, &sz)) {
            kill(pid, SIGKILL);
            while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
            *file_out = fn;
            *size_out = sz;
            printf("  interrupted %s with %s at %ld bytes\n",
                name, fn.c_str(), sz);
            fflush(stdout);
            ok = 1;
            break;
        }
        usleep(5000);
        elapsed += 5;
    }
    if (!ok) {
        fprintf(stderr, "timeout waiting for partial in %s for %s\n",
            watch_dir, name);
        kill(pid, SIGKILL);
        int status = 0;
        while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
    }
    return ok;
}

static int
read_inprogress_qid(const char *dir, std::string *qfn_out)
{
    std::string p = std::string(dir) + "/inprogress";
    DIR *d = opendir(p.c_str());
    if (!d)
        return 0;
    std::string found;
    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        std::string n(e->d_name);
        if (n.size() < 3 || n.compare(n.size() - 2, 2, ".q") != 0)
            continue;
        if (!found.empty()) {
            closedir(d);
            return 0;
        }
        found = n;
    }
    closedir(d);
    if (found.empty())
        return 0;
    *qfn_out = found;
    return 1;
}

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
    if (argc > 1 && strcmp(argv[1], "--send-one") == 0)
        return send_one_main(argc, argv);
    if (argc > 1 && strcmp(argv[1], "--resume-send") == 0)
        return resume_send_main(argc, argv);
    if (argc > 1 && strcmp(argv[1], "--dup-store") == 0)
        return dup_store_main(argc, argv);
    if (argc > 1 && (strcmp(argv[1], "--recv") == 0 ||
            strcmp(argv[1], "--recv-expect") == 0))
        return recv_main(argc, argv);
    if (argc > 1 && strcmp(argv[1], "--recv-download-check") == 0)
        return recv_download_check_main(argc, argv);
    if (argc > 1 && strcmp(argv[1], "--recv-dup-check") == 0)
        return recv_dup_check_main(argc, argv);

    printf("Dwyco server-routed attachment test\n");

    remove_tree(SENDER_DIR);
    remove_tree(RECV_DIR);
    unlink(SMALL_SRC);
    unlink(LARGE_SRC);
    unlink(SMALL_OUT);
    unlink(LARGE_OUT);
    unlink(PARTIAL_SRC);
    unlink(PARTIAL_OUT);
    unlink(TAIL_SRC);
    unlink(TAIL_OUT);
    unlink(BIG_SRC);
    unlink(BIG_OUT);

    if (!write_attachment(SMALL_SRC, SMALL_SIZE, 0x11) ||
            !write_attachment(LARGE_SRC, LARGE_SIZE, 0x5a) ||
            !write_attachment(PARTIAL_SRC, PARTIAL_SIZE, 0x33) ||
            !write_attachment(TAIL_SRC, PARTIAL_SIZE, 0x77) ||
            !write_attachment(BIG_SRC, PARTIAL_SIZE, 0x99)) {
        fprintf(stderr, "could not write test attachments\n");
        return 1;
    }
    if (file_hash64(SMALL_SRC, NULL) == 0 ||
            file_hash64(LARGE_SRC, NULL) == 0 ||
            file_hash64(PARTIAL_SRC, NULL) == 0 ||
            file_hash64(TAIL_SRC, NULL) == 0 ||
            file_hash64(BIG_SRC, NULL) == 0) {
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

    std::string xfer_dir_str = detect_xfer_dir();
    const char *xfer_dir = xfer_dir_str.c_str();
    printf("  xfer storage dir=%s\n", xfer_dir);
    fflush(stdout);

    // Only now does the receiver come online and pull from the server.
    char *recv_argv[] = {
        (char *)self, (char *)"--recv", (char *)RECV_DIR, sender_uid, 0
    };
    if (run_phase("receive from server", recv_argv, 5000) != 0) {
        fprintf(stderr, "FAIL: receiver phase failed\n");
        return 1;
    }

    long up_log_start = log_size(xfer_dir);
    std::set<std::string> known_parts;
    collect_names(xfer_dir, ".part", &known_parts);
    char *send_part_argv[] = {
        (char *)self, (char *)"--send-one", (char *)SENDER_DIR, recv_uid,
        (char *)PARTIAL_SRC, (char *)TXT_PARTIAL, 0
    };
    std::string part_fn;
    long part_at_kill = 0;
    if (!spawn_until_partial("start partial send to server", send_part_argv,
            xfer_dir, ".part", known_parts, INTERRUPT_BYTES, 120000,
            &part_fn, &part_at_kill)) {
        fprintf(stderr, "FAIL: could not interrupt partial upload\n");
        return 1;
    }
    sleep(2);
    std::string qid;
    if (!read_inprogress_qid(SENDER_DIR, &qid)) {
        fprintf(stderr, "FAIL: no persisted inprogress message after interrupt\n");
        return 1;
    }
    printf("  interrupted upload part=%s bytes=%ld qid=%s\n",
        part_fn.c_str(), part_at_kill, qid.c_str());
    fflush(stdout);

    char *resume_send_argv[] = {
        (char *)self, (char *)"--resume-send", (char *)SENDER_DIR,
        (char *)qid.c_str(), 0
    };
    if (run_phase("resume partial send to server", resume_send_argv, 5000) != 0) {
        fprintf(stderr, "FAIL: partial send resume failed\n");
        return 1;
    }
    std::string upload_att = part_fn.substr(0, part_fn.size() - 5);
    std::string up_log = read_log_since(xfer_dir, up_log_start);
    long restart_off = 0, recv_ok_size = 0;
    if (!log_line_contains(up_log, upload_att, "recv fail ") ||
            !log_line_long_after(up_log, upload_att, "locked recv restart ",
                &restart_off, 1) ||
            restart_off < INTERRUPT_BYTES - 4096 ||
            !log_line_long_after(up_log, upload_att, "recv ok ",
                &recv_ok_size, 1) ||
            recv_ok_size <= restart_off) {
        fprintf(stderr,
            "FAIL: server did not resume partial upload %s "
            "(interrupted=%ld restart_off=%ld recv_ok=%ld)\n",
            upload_att.c_str(), part_at_kill, restart_off, recv_ok_size);
        return 1;
    }
    printf("  upload resume OK: %s interrupted=%ld restart_off=%ld final=%ld\n",
        upload_att.c_str(), part_at_kill, restart_off, recv_ok_size);
    fflush(stdout);

    std::string xfer_subdir = std::string(RECV_DIR) + "/xfer";
    mkdir(xfer_subdir.c_str(), 0755);
    std::set<std::string> known_pulls;
    collect_names(xfer_subdir.c_str(), 0, &known_pulls);
    long down_log_start = log_size(xfer_dir);
    char *recv_part_argv[] = {
        (char *)self, (char *)"--recv-expect", (char *)RECV_DIR, sender_uid,
        (char *)TXT_PARTIAL, (char *)PARTIAL_SRC, (char *)PARTIAL_OUT, 0
    };
    std::string pull_fn;
    long pull_at_kill = 0;
    if (!spawn_until_partial("start partial read from server", recv_part_argv,
            xfer_subdir.c_str(), 0, known_pulls, INTERRUPT_BYTES, 120000,
            &pull_fn, &pull_at_kill)) {
        fprintf(stderr, "FAIL: could not interrupt partial download\n");
        return 1;
    }
    sleep(2);

    char *recv_resume_argv[] = {
        (char *)self, (char *)"--recv-expect", (char *)RECV_DIR, sender_uid,
        (char *)TXT_PARTIAL, (char *)PARTIAL_SRC, (char *)PARTIAL_OUT, 0
    };
    if (run_phase("resume partial read from server", recv_resume_argv, 5000) != 0) {
        fprintf(stderr, "FAIL: partial read resume failed\n");
        return 1;
    }
    std::string down_log = read_log_since(xfer_dir, down_log_start);
    long send_off = 0;
    if (!log_max_send_offset(down_log, pull_fn, &send_off) ||
            send_off < pull_at_kill - 4096 ||
            send_off >= PARTIAL_SIZE + 24 ||
            !log_line_contains(down_log, pull_fn, "send done") ||
            !log_line_contains(down_log, pull_fn, "got frok")) {
        fprintf(stderr,
            "FAIL: server did not resume partial download %s "
            "(interrupted=%ld send_off=%ld)\n",
            pull_fn.c_str(), pull_at_kill, send_off);
        return 1;
    }
    printf("  download resume OK: %s interrupted=%ld send_off=%ld\n",
        pull_fn.c_str(), pull_at_kill, send_off);
    fflush(stdout);

    char *send_tail_argv[] = {
        (char *)self, (char *)"--send-one", (char *)SENDER_DIR, recv_uid,
        (char *)TAIL_SRC, (char *)TXT_TAIL, 0
    };
    if (run_phase("send attachment for corrupted tail test",
            send_tail_argv, 5000) != 0) {
        fprintf(stderr, "FAIL: could not send corrupted tail attachment\n");
        return 1;
    }
    std::set<std::string> known_tail;
    collect_names(xfer_subdir.c_str(), 0, &known_tail);
    char *recv_tail_part_argv[] = {
        (char *)self, (char *)"--recv-expect", (char *)RECV_DIR, sender_uid,
        (char *)TXT_TAIL, (char *)TAIL_SRC, (char *)TAIL_OUT, 0
    };
    std::string tail_fn;
    long tail_at_kill = 0;
    if (!spawn_until_partial("start corrupted tail recv", recv_tail_part_argv,
            xfer_subdir.c_str(), 0, known_tail, INTERRUPT_BYTES, 120000,
            &tail_fn, &tail_at_kill)) {
        fprintf(stderr, "FAIL: could not interrupt corrupted tail recv\n");
        return 1;
    }
    sleep(2);
    std::string tail_path = xfer_subdir + "/" + tail_fn;
    if (!append_random_bytes(tail_path.c_str(), TAIL_GARBAGE, 0x5e)) {
        fprintf(stderr, "FAIL: could not append garbage to %s\n",
            tail_path.c_str());
        return 1;
    }
    printf("  appended %d garbage bytes to %s (%ld -> %ld)\n",
        TAIL_GARBAGE, tail_fn.c_str(), tail_at_kill,
        tail_at_kill + TAIL_GARBAGE);
    fflush(stdout);
    long tail_check_log_start = log_size(xfer_dir);
    char *check_tail_argv[] = {
        (char *)self, (char *)"--recv-download-check", (char *)RECV_DIR,
        (char *)"7", (char *)"0", 0
    };
    if (run_phase("finish corrupted tail recv (expect decrypt failure)",
            check_tail_argv, 5000) != 0) {
        fprintf(stderr, "FAIL: corrupted tail message was not rejected\n");
        return 1;
    }
    std::string tail_log = read_log_since(xfer_dir, tail_check_log_start);
    long tail_expected = 0, tail_off = 0;
    if (!log_send_size(tail_log, tail_fn, &tail_expected) ||
            !log_max_send_offset(tail_log, tail_fn, &tail_off) ||
            tail_off < tail_at_kill + TAIL_GARBAGE - 4096 ||
            tail_off >= tail_expected ||
            !log_line_contains(tail_log, tail_fn, "send done") ||
            !log_line_contains(tail_log, tail_fn, "got frok")) {
        fprintf(stderr,
            "FAIL: corrupted tail resume unexpected "
            "(interrupted=%ld expected=%ld off=%ld)\n",
            tail_at_kill, tail_expected, tail_off);
        return 1;
    }
    printf("  corrupt tail rejected: %s resumed_off=%ld expected=%ld\n",
        tail_fn.c_str(), tail_off, tail_expected);
    fflush(stdout);
    unlink(tail_path.c_str());

    long big_log_start = log_size(xfer_dir);
    char *send_big_argv[] = {
        (char *)self, (char *)"--send-one", (char *)SENDER_DIR, recv_uid,
        (char *)BIG_SRC, (char *)TXT_BIG, 0
    };
    if (run_phase("send attachment for oversize partial test",
            send_big_argv, 5000) != 0) {
        fprintf(stderr, "FAIL: could not send oversize partial attachment\n");
        return 1;
    }
    std::set<std::string> known_big;
    collect_names(xfer_subdir.c_str(), 0, &known_big);
    char *recv_big_part_argv[] = {
        (char *)self, (char *)"--recv-expect", (char *)RECV_DIR, sender_uid,
        (char *)TXT_BIG, (char *)BIG_SRC, (char *)BIG_OUT, 0
    };
    std::string big_fn;
    long big_at_kill = 0;
    if (!spawn_until_partial("start oversize partial recv", recv_big_part_argv,
            xfer_subdir.c_str(), 0, known_big, INTERRUPT_BYTES, 120000,
            &big_fn, &big_at_kill)) {
        fprintf(stderr, "FAIL: could not interrupt oversize partial recv\n");
        return 1;
    }
    sleep(2);
    std::string big_log = read_log_since(xfer_dir, big_log_start);
    long expected_size = 0;
    if (!log_send_size(big_log, big_fn, &expected_size) ||
            expected_size <= big_at_kill) {
        fprintf(stderr, "FAIL: could not determine expected size for %s\n",
            big_fn.c_str());
        return 1;
    }
    std::string big_path = xfer_subdir + "/" + big_fn;
    if (!pad_file(big_path.c_str(), expected_size + OVERSIZE_PAD)) {
        fprintf(stderr, "FAIL: could not pad %s\n", big_path.c_str());
        return 1;
    }
    printf("  padded partial %s to %ld (server expects %ld)\n",
        big_fn.c_str(), expected_size + OVERSIZE_PAD, expected_size);
    fflush(stdout);
    long big_check_log_start = log_size(xfer_dir);
    char *check_big_argv[] = {
        (char *)self, (char *)"--recv-download-check", (char *)RECV_DIR,
        (char *)"4", (char *)"0", 0
    };
    if (run_phase("detect oversize partial (expect fetch failure)",
            check_big_argv, 5000) != 0) {
        fprintf(stderr, "FAIL: oversize partial was not rejected\n");
        return 1;
    }
    if (path_size(big_path.c_str()) >= 0) {
        fprintf(stderr, "FAIL: oversize partial %s was not removed\n",
            big_path.c_str());
        return 1;
    }
    sleep(1);
    std::string big_check_log = read_log_since(xfer_dir, big_check_log_start);
    long clamped_off = 0;
    char oversize_key[256];
    snprintf(oversize_key, sizeof(oversize_key),
        "using size %ld instead of %ld", expected_size,
        expected_size + OVERSIZE_PAD);
    if (!log_line_contains(big_check_log, big_fn, oversize_key) ||
            !log_max_send_offset(big_check_log, big_fn, &clamped_off) ||
            clamped_off != expected_size) {
        fprintf(stderr,
            "FAIL: unexpected server response to oversize partial "
            "(expected=%ld off=%ld)\n", expected_size, clamped_off);
        return 1;
    }
    char *recv_big_argv[] = {
        (char *)self, (char *)"--recv-expect", (char *)RECV_DIR, sender_uid,
        (char *)TXT_BIG, (char *)BIG_SRC, (char *)BIG_OUT, 0
    };
    if (run_phase("refetch after oversize partial removal",
            recv_big_argv, 5000) != 0) {
        fprintf(stderr, "FAIL: refetch after oversize partial removal failed\n");
        return 1;
    }
    std::string big_resume_log = read_log_since(xfer_dir, big_check_log_start);
    char off_zero_key[256];
    snprintf(off_zero_key, sizeof(off_zero_key), "size %ld off 0",
        expected_size);
    if (!log_line_contains(big_resume_log, big_fn, off_zero_key) ||
            !log_line_contains(big_resume_log, big_fn, "got frok")) {
        fprintf(stderr, "FAIL: oversize partial was not refetched from 0\n");
        return 1;
    }
    printf("  oversize partial removed and refetched from 0: %s\n",
        big_fn.c_str());
    fflush(stdout);

    char *dup_store_argv[] = {
        (char *)self, (char *)"--dup-store", (char *)SENDER_DIR, recv_uid,
        (char *)TXT_DUP, 0
    };
    if (run_phase("replay same queued store (missed success response)",
            dup_store_argv, 5000) != 0) {
        fprintf(stderr, "FAIL: duplicate queued store did not return success\n");
        return 1;
    }
    char *recv_dup_argv[] = {
        (char *)self, (char *)"--recv-dup-check", (char *)RECV_DIR,
        sender_uid, (char *)TXT_DUP, 0
    };
    if (run_phase("verify duplicate store produced only one message",
            recv_dup_argv, 5000) != 0) {
        fprintf(stderr, "FAIL: duplicate store was not deduplicated by server\n");
        return 1;
    }

    printf("All server attachment tests passed.\n");
    return 0;
}
