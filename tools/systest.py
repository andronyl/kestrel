#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""Boot Kestrel in QEMU and test it through the serial console.

Interactive behaviour (line editing, ^C, ^Z and job control) is checked by
typing at the shell like a user would.  Everything else is covered by the
test programs and scripts in /test, which this script runs in the guest
and whose results it reports.
"""

import argparse
import os
import queue
import re
import subprocess
import sys
import threading
import time

PROMPT = re.compile(r"/[^\n]* # $")
ANSI = re.compile(r"\x1b\[[0-9;?]*[A-Za-z]")


class Console:
    def __init__(self, cmd, log):
        self.proc = subprocess.Popen(cmd, stdin=subprocess.PIPE,
                                     stdout=subprocess.PIPE,
                                     stderr=subprocess.STDOUT)
        self.buf = ""
        self.pending = ""	# an escape sequence split across reads
        self.log = log
        self.chunks = queue.Queue()
        threading.Thread(target=self._reader, daemon=True).start()

    def _reader(self):
        while True:
            data = os.read(self.proc.stdout.fileno(), 4096)
            if not data:
                self.chunks.put(None)
                return
            self.chunks.put(data.decode("latin-1"))

    def _pump(self, timeout):
        try:
            chunk = self.chunks.get(timeout=timeout)
        except queue.Empty:
            return
        if chunk is None:
            raise EOFError("QEMU exited")
        chunk = self.pending + chunk.replace("\r", "")
        self.pending = ""
        esc = chunk.rfind("\x1b")
        if esc >= 0 and not re.match(r"\x1b\[[0-9;?]*[A-Za-z]", chunk[esc:]) \
                and len(chunk) - esc < 16:
            chunk, self.pending = chunk[:esc], chunk[esc:]
        chunk = ANSI.sub("", chunk)
        self.log.write(chunk)
        self.log.flush()
        self.buf += chunk

    def expect(self, pattern, timeout=10):
        """Wait for pattern; return the text before it and consume both."""
        rx = re.compile(pattern) if isinstance(pattern, str) else pattern
        deadline = time.monotonic() + timeout
        while True:
            m = rx.search(self.buf)
            if m:
                before = self.buf[:m.start()]
                self.buf = self.buf[m.end():]
                return before, m
            left = deadline - time.monotonic()
            if left <= 0:
                raise TimeoutError(f"timed out waiting for {rx.pattern!r};"
                                   f" last output: {self.buf[-300:]!r}")
            self._pump(min(left, 0.2))

    def send(self, text):
        self.proc.stdin.write(text.encode("latin-1"))
        self.proc.stdin.flush()

    def run(self, command, timeout=10):
        """Type a command line and return its output (without the echo)."""
        self.send(command + "\r")
        self.expect(re.escape(command) + "\n", timeout)
        out, _ = self.expect(PROMPT, timeout)
        return out

    def close(self):
        self.proc.kill()
        self.proc.wait()


class Checker:
    def __init__(self):
        self.failures = 0
        self.count = 0

    def check(self, name, ok, detail=""):
        self.count += 1
        print(f"{'ok' if ok else 'FAIL'}  {name}" +
              ("" if ok else f"\n      {detail}"))
        if not ok:
            self.failures += 1


def interactive_tests(con, t):
    out = con.run("echo $((6 * 7))")
    t.check("shell evaluates arithmetic", out.strip() == "42", repr(out))

    # Canonical-mode line editing: erase a character, then a word.
    con.send("echo abx\x7fc\r")
    out, _ = con.expect(PROMPT)
    t.check("backspace erases a character", "abc\n" in out, repr(out))
    con.send("echo one two\x17three\r")
    out, _ = con.expect(PROMPT)
    t.check("^W erases a word", "one three\n" in out, repr(out))

    # ^C interrupts the foreground job but not the shell.
    con.send("sleep 30\r")
    time.sleep(0.5)
    con.send("\x03")
    con.expect(PROMPT, timeout=5)
    out = con.run("echo status=$?")
    t.check("^C kills the foreground job (status 130)",
            "status=130" in out, repr(out))

    # ^Z stops it; jobs, bg, fg and kill manage it.
    con.send("sleep 30\r")
    time.sleep(0.5)
    con.send("\x1a")
    out, _ = con.expect(PROMPT, timeout=5)
    t.check("^Z stops the foreground job", "Stopped" in out, repr(out))
    out = con.run("jobs")
    t.check("jobs lists the stopped job",
            re.search(r"\[1\]\+\s+Stopped\s+sleep 30", out) is not None,
            repr(out))
    out = con.run("bg")
    t.check("bg resumes it in the background", "sleep 30 &" in out, repr(out))
    out = con.run("jobs")
    t.check("job is running", "Running" in out, repr(out))
    con.run("kill %1")
    time.sleep(0.3)
    out = con.run("jobs; echo end")
    t.check("killed job is reported and removed",
            "Terminated" in out and out.strip().endswith("end"), repr(out))

    # A stopped job that reads the terminal can be brought back with fg.
    con.send("cat\r")
    time.sleep(0.5)
    con.send("\x1a")
    con.expect(PROMPT, timeout=5)
    con.send("fg\r")
    con.expect("cat\n", timeout=5)
    con.send("typed after fg\r")
    con.expect("typed after fg\ntyped after fg\n", timeout=5)
    con.send("\x04")
    con.expect(PROMPT, timeout=5)
    t.check("fg returns a job to the terminal; ^D ends its input", True)

    # A background job reading the terminal is stopped by SIGTTIN.
    out = con.run("cat &")
    time.sleep(0.5)
    out = con.run("jobs")
    t.check("background read from the terminal stops the job (SIGTTIN)",
            "Stopped" in out, repr(out))
    con.run("kill -9 %1")
    con.run("wait")

    out = con.run("sh -c 'exit 7'; echo $?")
    t.check("nested shell exit status", out.strip() == "7", repr(out))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--kernel", default="build/kernel.elf")
    ap.add_argument("--initrd", default="build/initrd.tar")
    ap.add_argument("--qemu", default="qemu-system-i386")
    ap.add_argument("--log", default="build/systest.log")
    args = ap.parse_args()

    cmd = [args.qemu, "-kernel", args.kernel, "-initrd", args.initrd,
           "-m", "512M", "-display", "none", "-serial", "stdio",
           "-no-reboot", "-monitor", "none"]
    t = Checker()
    with open(args.log, "w") as log:
        con = Console(cmd, log)
        try:
            # The checks below are about Kestrel's own shell and terminal
            # driver, whatever the login shell is.
            _, m = con.expect(r"(/ # $|root@kestrel:[^\n]*# )", timeout=30)
            if m.group(1) != "/ # ":
                time.sleep(1)
                con.buf = ""
                con.send("exec /bin/sh -l\r")
                con.expect(PROMPT, timeout=10)
            interactive_tests(con, t)

            con.send("/test/run\r")
            out, m = con.expect(r"RESULT: (\d+) passed, (\d+) failed\n",
                                timeout=600)
            print(out.split("/test/run\n", 1)[-1].rstrip())
            t.check("in-system test suite", m.group(2) == "0",
                    f"{m.group(2)} test programs failed")
        except (TimeoutError, EOFError) as e:
            t.check("console session", False, str(e))
        finally:
            con.close()

    print(f"\n{t.count - t.failures}/{t.count} checks passed"
          f" (console log: {args.log})")
    return 1 if t.failures else 0


if __name__ == "__main__":
    sys.exit(main())
