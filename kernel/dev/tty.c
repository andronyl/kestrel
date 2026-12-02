/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * Terminal line discipline.
 *
 * Input arrives from drivers in interrupt context via tty_input().  In
 * canonical mode characters accumulate in tty->line, where they can be
 * edited, until a line delimiter moves them into the read buffer.  In
 * non-canonical mode they go straight to the read buffer and reads obey
 * VMIN/VTIME.  Every slot of the read buffer carries flag bits so that
 * line boundaries and end-of-file survive buffering.
 *
 * State shared with tty_input() is only touched with interrupts off.
 */
#include <proc.h>
#include <tty.h>
#include <vfs.h>
#include <x86.h>

#include <abi/poll.h>
#include <abi/socket.h>

#define SLOT_EOL	0x100	/* this slot ends a line */
#define SLOT_EOF	0x200	/* end-of-file marker carrying no data */

#define CTRL(c)		((c) & 0x1f)

static inline bool L(const struct tty *t, unsigned f)
{
	return t->termios.c_lflag & f;
}

static inline bool I(const struct tty *t, unsigned f)
{
	return t->termios.c_iflag & f;
}

void tty_init(struct tty *tty, const char *name,
    void (*putc)(struct tty *, char))
{
	struct __k_termios *t = &tty->termios;

	memset(tty, 0, sizeof(*tty));
	tty->name = name;
	tty->putc = putc;
	tty->winsize.ws_row = 25;
	tty->winsize.ws_col = 80;

	t->c_iflag = ICRNL | IXON;
	t->c_oflag = OPOST | ONLCR;
	t->c_cflag = CS8 | CREAD | CLOCAL;
	t->c_lflag = ISIG | ICANON | ECHO | ECHOE | ECHOK | IEXTEN;
	t->c_ispeed = t->c_ospeed = B38400;
	t->c_cc[VINTR] = CTRL('C');
	t->c_cc[VQUIT] = CTRL('\\');
	t->c_cc[VERASE] = 0x7f;
	t->c_cc[VKILL] = CTRL('U');
	t->c_cc[VEOF] = CTRL('D');
	t->c_cc[VTIME] = 0;
	t->c_cc[VMIN] = 1;
	t->c_cc[VSTART] = CTRL('Q');
	t->c_cc[VSTOP] = CTRL('S');
	t->c_cc[VSUSP] = CTRL('Z');
	t->c_cc[VWERASE] = CTRL('W');
}

/* Output, with OPOST processing. */
static void out_char(struct tty *tty, char c)
{
	const struct __k_termios *t = &tty->termios;

	if (t->c_oflag & OPOST) {
		if (c == '\n' && (t->c_oflag & ONLCR)) {
			tty->putc(tty, '\r');
			tty->column = 0;
		} else if (c == '\r' && (t->c_oflag & OCRNL)) {
			c = '\n';
		}
	}
	tty->putc(tty, c);

	if (c == '\r' || c == '\n')
		tty->column = 0;
	else if (c == '\t')
		tty->column = (tty->column | 7) + 1;
	else if (c == '\b') {
		if (tty->column)
			tty->column--;
	} else if ((unsigned char)c >= 0x20)
		tty->column++;
}

static bool is_ctrl(char c)
{
	return (unsigned char)c < 0x20 || c == 0x7f;
}

/* Echo, showing control characters as ^X. */
static void echo_char(struct tty *tty, char c)
{
	if (is_ctrl(c) && c != '\n' && c != '\t') {
		out_char(tty, '^');
		out_char(tty, c == 0x7f ? '?' : c + '@');
	} else {
		out_char(tty, c);
	}
}

static unsigned rb_count(const struct tty *tty)
{
	return tty->rtail - tty->rhead;
}

static bool rb_put(struct tty *tty, uint16_t slot)
{
	if (rb_count(tty) >= TTY_BUF_SIZE)
		return false;
	tty->rbuf[tty->rtail++ % TTY_BUF_SIZE] = slot;
	if (slot & SLOT_EOL)
		tty->lines++;
	return true;
}

static void flush_input(struct tty *tty)
{
	tty->rhead = tty->rtail = 0;
	tty->lines = 0;
	tty->line_len = 0;
}

/* Move the edited line to the read buffer. */
static void commit_line(struct tty *tty, bool eof)
{
	unsigned n = tty->line_len;

	if (n == 0 && eof) {
		rb_put(tty, SLOT_EOF | SLOT_EOL);
	} else {
		for (unsigned i = 0; i < n; i++) {
			uint16_t slot = (unsigned char)tty->line[i];
			if (i == n - 1)
				slot |= SLOT_EOL;
			if (!rb_put(tty, slot))
				break;
		}
	}
	tty->line_len = 0;
}

/* Visible width of the line so far, for erasing tabs. */
static unsigned line_width(struct tty *tty, unsigned upto)
{
	unsigned col = 0;

	for (unsigned i = 0; i < upto; i++) {
		char c = tty->line[i];
		if (c == '\t')
			col = (col | 7) + 1;
		else if (is_ctrl(c))
			col += 2;
		else
			col++;
	}
	return col;
}

static void erase_char(struct tty *tty)
{
	if (tty->line_len == 0)
		return;
	char c = tty->line[--tty->line_len];
	if (!L(tty, ECHO) || !L(tty, ECHOE))
		return;

	unsigned width;
	if (c == '\t')
		width = line_width(tty, tty->line_len + 1) -
		    line_width(tty, tty->line_len);
	else
		width = is_ctrl(c) ? 2 : 1;
	while (width--) {
		out_char(tty, '\b');
		out_char(tty, ' ');
		out_char(tty, '\b');
	}
}

static void erase_word(struct tty *tty)
{
	while (tty->line_len && (tty->line[tty->line_len - 1] == ' ' ||
	    tty->line[tty->line_len - 1] == '\t'))
		erase_char(tty);
	while (tty->line_len && tty->line[tty->line_len - 1] != ' ' &&
	    tty->line[tty->line_len - 1] != '\t')
		erase_char(tty);
}

static void signal_fg(struct tty *tty, int sig, char c)
{
	if (!L(tty, NOFLSH))
		flush_input(tty);
	if (L(tty, ECHO))
		echo_char(tty, c);
	if (tty->pgrp)
		signal_send_pgrp(tty->pgrp, sig);
}

void tty_input(struct tty *tty, char c)
{
	const __k_cc_t *cc = tty->termios.c_cc;

	if (I(tty, ISTRIP))
		c &= 0x7f;
	if (c == '\r') {
		if (I(tty, IGNCR))
			return;
		if (I(tty, ICRNL))
			c = '\n';
	} else if (c == '\n' && I(tty, INLCR)) {
		c = '\r';
	}

	/* Flow control: STOP holds output, START (or with IXANY, any key)
	 * lets it go. */
	if (I(tty, IXON)) {
		if (c == cc[VSTOP] && cc[VSTOP]) {
			tty->stopped = true;
			return;
		}
		if (tty->stopped && (c == cc[VSTART] || I(tty, IXANY))) {
			tty->stopped = false;
			wakeup(&tty->column);
			if (c == cc[VSTART])
				return;
		} else if (c == cc[VSTART] && cc[VSTART]) {
			return;
		}
	}

	if (L(tty, ISIG)) {
		if (c == cc[VINTR] && cc[VINTR]) {
			signal_fg(tty, SIGINT, c);
			return;
		}
		if (c == cc[VQUIT] && cc[VQUIT]) {
			signal_fg(tty, SIGQUIT, c);
			return;
		}
		if (c == cc[VSUSP] && cc[VSUSP]) {
			signal_fg(tty, SIGTSTP, c);
			return;
		}
	}

	if (L(tty, ICANON)) {
		if (c == cc[VERASE] && cc[VERASE]) {
			erase_char(tty);
			return;
		}
		if (c == cc[VWERASE] && cc[VWERASE] && L(tty, IEXTEN)) {
			erase_word(tty);
			return;
		}
		if (c == cc[VKILL] && cc[VKILL]) {
			if (L(tty, ECHOK) && !L(tty, ECHOE)) {
				tty->line_len = 0;
				echo_char(tty, c);
				out_char(tty, '\n');
			} else {
				while (tty->line_len)
					erase_char(tty);
			}
			return;
		}
		if (c == cc[VEOF] && cc[VEOF]) {
			commit_line(tty, true);
			wakeup(tty);
			return;
		}
		bool eol = c == '\n' || (cc[VEOL] && c == cc[VEOL]);
		if (!eol && tty->line_len >= TTY_LINE_MAX - 1) {
			out_char(tty, '\a');
			return;
		}
		tty->line[tty->line_len++] = c;
		if (L(tty, ECHO) || (c == '\n' && L(tty, ECHONL)))
			echo_char(tty, c);
		if (eol) {
			commit_line(tty, false);
			wakeup(tty);
		}
		return;
	}

	if (rb_put(tty, (unsigned char)c) && L(tty, ECHO))
		echo_char(tty, c);
	wakeup(tty);
}

void tty_hangup(struct tty *tty)
{
	if (tty->pgrp) {
		signal_send_pgrp(tty->pgrp, SIGHUP);
		signal_send_pgrp(tty->pgrp, SIGCONT);
	}
	for (struct proc *p = ptable; p < &ptable[NPROC]; p++)
		if (p->state != P_UNUSED && p->ctty == tty)
			p->ctty = NULL;
	tty->sid = 0;
	tty->pgrp = 0;
	tty->stopped = false;
	wakeup(&tty->column);
}

/*
 * A background process touching its controlling terminal gets a job
 * control signal, unless it would be pointless.
 */
static int job_control_check(struct tty *tty, int sig)
{
	struct proc *p = current;

	if (p->ctty != tty || !tty->pgrp || p->pgid == tty->pgrp)
		return 0;
	if (signal_ignored(p, sig) || signal_blocked(p, sig))
		return sig == SIGTTIN ? -EIO : 0;
	signal_send_pgrp(p->pgid, sig);
	return -ERESTARTSYS;
}

int tty_open(struct tty *tty, struct file *f)
{
	struct proc *p = current;

	f->priv = tty;
	if (p && !(f->flags & O_NOCTTY) && p->sid == p->tgid && !p->ctty &&
	    tty->sid == 0) {
		p->ctty = tty;
		tty->sid = p->sid;
		tty->pgrp = p->pgid;
	}
	return 0;
}

/* Room in the input queue, for a pty master's writes. */
unsigned tty_input_room(struct tty *tty)
{
	unsigned used = rb_count(tty);

	return used < TTY_BUF_SIZE - 1 ? TTY_BUF_SIZE - 1 - used : 0;
}

static ssize_t read_canonical(struct tty *tty, char *buf, size_t n,
    bool nonblock)
{
	uint32_t flags = irq_save();
	size_t done = 0;
	int err;

	while (tty->lines == 0) {
		if (tty->hungup) {
			irq_restore(flags);
			return 0;
		}
		if (nonblock) {
			irq_restore(flags);
			return -EAGAIN;
		}
		err = sleep_on(tty, true);
		if (err) {
			irq_restore(flags);
			return err;
		}
	}

	while (done < n && rb_count(tty)) {
		uint16_t slot = tty->rbuf[tty->rhead % TTY_BUF_SIZE];
		if (slot & SLOT_EOF) {
			if (done == 0) {
				tty->rhead++;
				tty->lines--;
			}
			break;
		}
		tty->rhead++;
		buf[done++] = slot & 0xff;
		if (slot & SLOT_EOL) {
			tty->lines--;
			break;
		}
	}
	irq_restore(flags);
	return done;
}

static ssize_t read_raw(struct tty *tty, char *buf, size_t n, bool nonblock)
{
	unsigned vmin = tty->termios.c_cc[VMIN];
	unsigned vtime = tty->termios.c_cc[VTIME];
	uint64_t timeout = (uint64_t)vtime * HZ / 10;
	uint32_t flags = irq_save();
	size_t want = MIN((size_t)vmin, n);
	int err = 0;

	if (nonblock || (vmin == 0 && vtime == 0)) {
		want = 0;
	} else if (vmin == 0) {
		/* Wait at most VTIME for the first byte. */
		uint64_t deadline = ticks + timeout;
		while (!rb_count(tty) && ticks < deadline && !tty->hungup &&
		    !(err = sleep_on_deadline(tty, true, deadline)))
			;
		want = 0;
	} else {
		/* Wait for VMIN bytes; VTIME, if set, is an inter-byte timer. */
		unsigned seen = rb_count(tty);
		uint64_t deadline = 0;
		while (rb_count(tty) < want && !err && !tty->hungup) {
			if (vtime && seen) {
				if (ticks >= deadline)
					break;
				err = sleep_on_deadline(tty, true, deadline);
			} else {
				err = sleep_on(tty, true);
			}
			if (rb_count(tty) != seen) {
				seen = rb_count(tty);
				deadline = ticks + timeout;
			}
		}
	}

	size_t done = 0;
	while (done < n && rb_count(tty)) {
		uint16_t slot = tty->rbuf[tty->rhead++ % TTY_BUF_SIZE];
		if (slot & SLOT_EOL)
			tty->lines--;
		if (!(slot & SLOT_EOF))
			buf[done++] = slot & 0xff;
	}
	irq_restore(flags);

	if (done == 0 && err)
		return err;
	if (done == 0 && nonblock && want == 0 && vmin)
		return -EAGAIN;
	return done;
}

ssize_t tty_read(struct file *f, void *buf, size_t n, off_t *off)
{
	struct tty *tty = f->priv;
	bool nonblock = f->flags & O_NONBLOCK;
	int err;
	(void)off;

	err = job_control_check(tty, SIGTTIN);
	if (err)
		return err;
	if (n == 0)
		return 0;
	ssize_t ret = L(tty, ICANON) ? read_canonical(tty, buf, n, nonblock) :
	    read_raw(tty, buf, n, nonblock);
	if (ret > 0)
		wakeup(&tty->rhead);	/* writers waiting for input room */
	return ret;
}

ssize_t tty_write(struct file *f, const void *buf, size_t n, off_t *off)
{
	struct tty *tty = f->priv;
	const char *s = buf;
	(void)off;

	if (L(tty, TOSTOP)) {
		int err = job_control_check(tty, SIGTTOU);
		if (err)
			return err;
	}
	if (tty->hungup)
		return -EIO;
	for (size_t i = 0; i < n; i++) {
		/* Leave room for a CR before LF; wait while output is held. */
		while (tty->stopped ||
		    (tty->write_room && tty->write_room(tty) < 2)) {
			if (i)
				return i;
			if (f->flags & O_NONBLOCK)
				return -EAGAIN;
			int err = sleep_on(&tty->column, true);
			if (err)
				return err;
			if (tty->hungup)
				return -EIO;
		}
		out_char(tty, s[i]);
	}
	return n;
}

int tty_poll(struct file *f)
{
	struct tty *tty = f->priv;
	bool readable = L(tty, ICANON) ? tty->lines > 0 : rb_count(tty) > 0;
	int ev = readable ? POLLIN : 0;

	if (tty->hungup)
		return ev | POLLIN | POLLHUP;
	if (!tty->stopped && (!tty->write_room || tty->write_room(tty) >= 2))
		ev |= POLLOUT;
	return ev;
}

static int set_termios(struct tty *tty, const struct __k_termios *t,
    bool flush)
{
	uint32_t flags = irq_save();
	bool was_canon = L(tty, ICANON);

	tty->termios = *t;
	if (tty->stopped && !I(tty, IXON)) {
		tty->stopped = false;	/* no flow control, nothing held */
		wakeup(&tty->column);
	}
	if (flush) {
		flush_input(tty);
	} else if (was_canon && !L(tty, ICANON) && tty->line_len) {
		/* Leaving canonical mode makes a partial line readable. */
		for (unsigned i = 0; i < tty->line_len; i++)
			rb_put(tty, (unsigned char)tty->line[i]);
		tty->line_len = 0;
	}
	irq_restore(flags);
	wakeup(tty);
	return 0;
}

static bool pgrp_in_session(pid_t pgrp, pid_t sid)
{
	for (struct proc *p = ptable; p < &ptable[NPROC]; p++)
		if (p->state != P_UNUSED && p->state != P_ZOMBIE &&
		    p->pgid == pgrp && p->sid == sid)
			return true;
	return false;
}

int tty_ioctl(struct file *f, unsigned long req, void *arg)
{
	struct tty *tty = f->priv;
	struct proc *p = current;
	struct __k_termios t;
	pid_t pgrp;
	int err;

	switch (req) {
	case TCGETS:
		return copy_to_user(arg, &tty->termios, sizeof(tty->termios));
	case TCSETS:
	case TCSETSW:
	case TCSETSF:
		err = job_control_check(tty, SIGTTOU);
		if (err)
			return err;
		if (copy_from_user(&t, arg, sizeof(t)))
			return -EFAULT;
		return set_termios(tty, &t, req == TCSETSF);
	case TCXONC:
		switch ((uintptr_t)arg) {
		case TCOOFF:
			tty->stopped = true;
			return 0;
		case TCOON:
			tty->stopped = false;
			wakeup(&tty->column);
			return 0;
		case TCIOFF:
		case TCION: {
			/* Ask the other end to stop or start sending. */
			char c = tty->termios.c_cc[(uintptr_t)arg == TCIOFF ?
			    VSTOP : VSTART];
			if (c)
				tty->putc(tty, c);
			return 0;
		}
		default:
			return -EINVAL;
		}
	case TCFLSH: {
		uint32_t flags;
		if ((uintptr_t)arg == TCIFLUSH || (uintptr_t)arg == TCIOFLUSH) {
			flags = irq_save();
			flush_input(tty);
			irq_restore(flags);
		} else if ((uintptr_t)arg != TCOFLUSH) {
			return -EINVAL;
		}
		return 0;
	}
	case TIOCGPGRP:
		if (p->ctty != tty)
			return -ENOTTY;
		return copy_to_user(arg, &tty->pgrp, sizeof(pid_t));
	case TIOCSPGRP:
		if (p->ctty != tty)
			return -ENOTTY;
		err = job_control_check(tty, SIGTTOU);
		if (err)
			return err;
		if (copy_from_user(&pgrp, arg, sizeof(pgrp)))
			return -EFAULT;
		if (pgrp <= 0)
			return -EINVAL;
		if (!pgrp_in_session(pgrp, p->sid))
			return -EPERM;
		tty->pgrp = pgrp;
		return 0;
	case TIOCGSID:
		if (p->ctty != tty || !tty->sid)
			return -ENOTTY;
		return copy_to_user(arg, &tty->sid, sizeof(pid_t));
	case FIONREAD: {
		int n = rb_count(tty);
		return copy_to_user(arg, &n, sizeof(n));
	}
	case TIOCGWINSZ:
		return copy_to_user(arg, &tty->winsize, sizeof(tty->winsize));
	case TIOCSWINSZ: {
		struct __k_winsize ws;
		if (copy_from_user(&ws, arg, sizeof(ws)))
			return -EFAULT;
		if (memcmp(&ws, &tty->winsize, sizeof(ws)) != 0) {
			tty->winsize = ws;
			if (tty->pgrp)
				signal_send_pgrp(tty->pgrp, SIGWINCH);
		}
		return 0;
	}
	case TIOCSCTTY:
		/* Opening it may already have made it ours (no O_NOCTTY). */
		if (p->ctty == tty && tty->sid == p->sid)
			return 0;
		if (p->sid != p->tgid || p->ctty)
			return -EPERM;
		if (tty->sid && tty->sid != p->sid)
			return -EPERM;
		p->ctty = tty;
		tty->sid = p->sid;
		tty->pgrp = p->pgid;
		return 0;
	case TIOCNOTTY:
		if (p->ctty != tty)
			return -ENOTTY;
		if (p->sid == p->tgid)
			tty_hangup(tty);
		else
			p->ctty = NULL;
		return 0;
	default:
		return -ENOTTY;
	}
}
