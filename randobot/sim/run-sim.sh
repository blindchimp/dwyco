#!/bin/sh
#
# run-sim.sh -- dry-run of randobot's reviewer-message ingest and send decisions
# with a scratch IP-log database so the geo path is exercised too.
#
# Run from anywhere:
#   /tmp/rb/run-sim.sh
#
# WHAT IS SIMULATED
# -----------------
# The 8th command-line argument "sim" turns on dry-run mode. No zaps are
# composed or sent; every would-be send is printed as a "SIM ..." line instead.
# Nothing is fetched from the live servers and outbox/ stays empty.
#
# What the simulator does, in order:
#   1. Normal startup still runs: schema migration, hash2 backfill and (in
#      reviewer mode) update_hashes() all happen as they do in production.
#   2. Creates 4 random login UIDs in the logins table, alternating
#      wants_freebies=0,1,0,1 with time=now. These are synthetic; the UIDs are
#      random 10-byte values shown as 20 hex characters.
#   3. Because an IP-log DB is supplied (/tmp/iplog.sqlite3), it injects one
#      fake iplog and iplog2 row for EACH synthetic UID using RFC 5737
#      documentation IPs (203.0.113.x, 198.51.100.x, 192.0.2.x) and fixed
#      test locations (Denver, Paris, Tokyo, Sydney). This is what makes the
#      geo lookups below return non-empty loc/lat/lon.
#   4. Scans /tmp/pics/*.fle and queues the first 4 files whose hash2 is not
#      already in randos as "reviewer" picture messages. Each message carries
#      a fake mid (sim-fresh-N) and JSON revhelp containing the real v1 and
#      v2 hashes of that file. Creator UID is one of the 4 synthetic logins,
#      so reviewer attribution (effective_uid = creator) is exercised.
#   5. Queues one picture already in randos as a duplicate, plus 4 text-only
#      messages: "yes", "seeder", "noseeder" from the reviewer, and "first"
#      from a non-reviewer UID (to exercise the grace-period branch).
#   6. Drains that queue through the SAME process_inbound_msg() function the
#      real inbox uses, then runs uid_due_randos()/do_rando() and
#      uid_due_freebie()/do_freebie() for up to 3 of the synthetic logins.
#   7. Everything from step 2 onward is wrapped in outer transactions on both
#      rando.sql and /tmp/iplog.sqlite3, rolled back at the end, so both DBs
#      are logically unchanged.
#
# EXPECTED OUTPUT (random values are noted in brackets)
# -----------------------------------------------------
# Exit status must be 0. Output should contain, in this order:
#
#   === SIM start (all DB changes will be rolled back) ===
#   SIM login uid=<20 hex> wants_freebies=<0|1>          (exactly 4 lines,
#                                                         alternating 0,1,0,1)
#   SIM iplog uid=<same 20 hex> ip=<fake IP> geo=<city> lat=<n> lon=<n>  (4 lines)
#   SIM queued fresh reviewer pic mid=sim-fresh-N file=<name>.fle   (4 lines)
#   SIM queued duplicate reviewer pic mid=sim-dup-5 file=<name>.fle (1 line)
#
# For each fresh pic:
#   SIM inbound mid=sim-fresh-N from=<reviewer uid in hex> has_att=1 txt={"hash":"...","hash2":"...","review":"nope"}
#   SIM ingest -> mid=sim-fresh-N file=<name>.fle from=<one of the 4 login uids> hash=<40 hex> hash2=<64 hex>
#   SIM db insert recv_loc from_uid=<creator uid> hash2=<64 hex> geo=<creator's city>
#   SIM db insert recv_loc2 from_uid=<creator uid> hash2=<64 hex> lat=<n> lon=<n>
#   SIM reply -> uid=<reviewer>: Thanks, got your message, I'll send you a random message soon!
#
# For the duplicate:
#   SIM reply -> uid=<reviewer>: Sorry, already seen that one, please send some new content for me to use.
#   SIM duplicate ingest -> mid=sim-dup-5 hash2=<64 hex> (reply: already seen)
#
# For the text messages:
#   SIM reply -> ... Send me a zap with a pic... I'll send you a random pic in return. NOTE! ...
#   SIM reply -> ... Ok, I won't send you any messages.        ("seeder")
#   SIM reply -> ... Ok, stop seeding.                         ("noseeder")
#   SIM db insert grace uid=<20 hex>                           ("first", no reply)
#
# Then the scheduler decisions:
#   SIM due randos total=<N>
#   SIM do_rando for uid=<sim login hex> (action below)        (up to 3 times)
#   SIM rando -> huid=<uid> file=<name>.fle hash=<40 hex> hash2=<64 hex> from=<creator uid>
#   SIM tag -> creator=<creator uid> {"hash" : "...", "hash2" : "...", "loc" : "<RECIPIENT city>", "lat" : "...", "lon" : "..."}
#   SIM send rando -> uid=<uid> text={"loc":"<PIC city>","lat":"...","lon":"..."}
#   SIM db insert sent_geo to_uid=<uid> hash2=<64 hex> geo=<PIC city>
#   SIM db insert sent_geo2 to_uid=<uid> hash2=<64 hex> lat=<n> lon=<n>
#   SIM db insert sent_to to_uid=<uid> hash2=<64 hex>
#
#   SIM due freebies total=<N>
#   SIM do_freebie for uid=<sim login hex> (action below)      (up to 3 times)
#   SIM freebie -> huid=<uid> file=<name>.fle hash=<40 hex> hash2=<64 hex> from=<creator uid>
#   SIM tag -> creator=<creator uid> {..., "loc" : "<RECIPIENT city>", ...}
#   [SIM db insert sent_geo / sent_geo2 ...]                   (only if the
#   SIM send freebie -> uid=<uid> text={"loc":"<PIC city>",...}  chosen old pic
#                                                               has a recorded location;
#                                                               otherwise text={})
#   SIM db insert sent_freebie to_uid=<uid> hash2=<64 hex>
#
#   === SIM done; DB changes rolled back ===
#
# CORRECTNESS NOTES
# -----------------
# * Two DIFFERENT geo sources are on purpose:
#     - "SIM tag -> creator=..." is built from the RECIPIENT's iplog row
#       (do_rando/do_freebie look up huid), so it must show one of the four
#       injected cities for every simulated recipient.
#     - "SIM send ... text=..." is built from recv_loc/recv_loc2 for the PICTURE
#       hash2. For freshly ingested sim pics that is the CREATOR's injected
#       city; for recycled old freebie pics it is whatever was already in
#       rando.sql (possibly absent -> text={}), which is also correct.
# * hash is always 40 hex chars (SHA-1 of first 4 KiB) and hash2 is always
#   64 hex chars (SHA-256 of little-endian file size + strided 1 KiB windows).
#   You may see two different pics with the SAME hash but DIFFERENT hash2.
#   That is the collision this upgrade fixes: dedup/joins must use hash2, so
#   both pics are accepted and neither is reported as a duplicate.
# * The duplicate pic is rejected by hash2, not by hash, and is unlinked only
#   in real mode; in sim mode the file in /tmp/pics is never touched.
# * Random parts: login UIDs, which login is the creator, which fresh pics are
#   picked if the DB changes, which old pics the freebie picker draws, the
#   due-UID counts/order, and which city maps to which UID. The stable parts
#   are the line structure, reply texts, hash lengths, 4+4+1+4 messages, at
#   most 3 rando and 3 freebie actions, and non-empty RECIPIENT geo in tags.
# * To confirm no DB changes: `sqlite3 rando.sql .dump` and
#   `sqlite3 /tmp/iplog.sqlite3 .dump` before and after must be identical.
#   Only SQLite's file change counter bytes differ.
#
set -e
cd "$(dirname "$0")"

PICS=/tmp/pics
IPLOG=/tmp/iplog.sqlite3
if [ ! -d "$PICS" ]; then
    echo "missing $PICS" >&2
    exit 1
fi

sqlite3 "$IPLOG" <<'SQL'
create table if not exists iplog(ip text, id text, time integer, geo text, unique(ip,id,time,geo) on conflict ignore);
create table if not exists iplog2(ip text, id text, time integer, lat text, lon text, unique(ip,id,time,lat,lon) on conflict ignore);
create index if not exists ip_idx on iplog(ip);
create index if not exists ip_id_idx on iplog(id);
create index if not exists ip2_idx on iplog2(ip);
create index if not exists ip2_id_idx on iplog2(id);
SQL

./randobot "" "" "$PICS" "$IPLOG" 3 25200 sim 2>> randobot.log
