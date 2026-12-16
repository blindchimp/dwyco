LH/xfer test scripts

These python3 tests exercise the xfer TEST build (xfer.cc compiled with TEST)
and its network protocol. They expect a working directory (default
/tmp/xfer-test) containing:

  xfer              test build of xfer
  vc                LH interpreter
  dwyco_dh_pub.dif  public key fixture
  lfile             8192-byte transfer fixture
  trcv.lh            client-side upload test script
  tsnd.lh            client-side download test script

Setup from the dwyco repo (substitute the path to your built vc):

  mkdir -p /tmp/xfer-test
  cp dwyco/xfer/tests/* /tmp/xfer-test/
  cp build-xfer/xfer /tmp/xfer-test/
  cp /path/to/vc /tmp/xfer-test/vc
  cd /tmp/xfer-test

Run:

  python3 run_tests2.py          normal recv4/send3 transfer and resume tests
  python3 adversarial_tests.py   malformed inputs, oversize files, forced timeouts
  python3 adversarial_extra.py   malformed handshake and response shapes

To stage in a different directory:

  XFER_TEST_DIR=/path/to/stage python3 /path/to/tests/run_tests2.py

Notes:
- run_tests.py is an earlier version of the normal-transfer test; use
  run_tests2.py instead.
- adversarial_tests.py takes about 60 seconds because it runs two
  forced-timeout cases in parallel.
- Servers bind local TCP ports starting around 19010 and 19200; make sure
  those ports are free.
- The xfer process writes xfer.log in its working directory.
- adversarial_results.txt and adversarial_extra_results.txt contain output
  saved from earlier runs.
