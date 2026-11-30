/* SPDX-License-Identifier: BSD-2-Clause */
/* The frame buffer: mode information, mapping, and graphics mode. */
#include <fcntl.h>
#include <linux/fb.h>
#include <stdint.h>
#include <stdlib.h>
#include <sys/ioctl.h>
#include <sys/kd.h>
#include <sys/mman.h>
#include <unistd.h>

#include "test.h"

int main(int argc, char **argv)
{
	struct fb_var_screeninfo var, v2;
	struct fb_fix_screeninfo fix;
	int fd = open("/dev/fb0", O_RDWR);
	int con, mode = -1;

	if (fd < 0) {
		printf("ok 1 - # SKIP no frame buffer\n");
		return 0;
	}
	CHECK(ioctl(fd, FBIOGET_VSCREENINFO, &var) == 0 &&
	    var.bits_per_pixel == 32 && var.xres >= 640, "FBIOGET_VSCREENINFO");
	CHECK(ioctl(fd, FBIOGET_FSCREENINFO, &fix) == 0 &&
	    fix.line_length == var.xres_virtual * 4 &&
	    fix.smem_len >= fix.line_length * var.yres, "FBIOGET_FSCREENINFO");

	v2 = var;
	v2.xres = v2.xres_virtual = 800;
	v2.yres = v2.yres_virtual = 600;
	v2.activate = FB_ACTIVATE_TEST;
	unsigned old_xres = var.xres;
	CHECK(ioctl(fd, FBIOPUT_VSCREENINFO, &v2) == 0 && v2.xres == 800 &&
	    ioctl(fd, FBIOGET_VSCREENINFO, &var) == 0 && var.xres == old_xres,
	    "FB_ACTIVATE_TEST checks a mode without setting it");
	v2.bits_per_pixel = 12;
	CHECK(ioctl(fd, FBIOPUT_VSCREENINFO, &v2) < 0 && errno == EINVAL,
	    "unsupported depth: EINVAL");
	v2.bits_per_pixel = 32;
	v2.activate = FB_ACTIVATE_NOW;
	CHECK(ioctl(fd, FBIOPUT_VSCREENINFO, &v2) == 0 &&
	    ioctl(fd, FBIOGET_VSCREENINFO, &var) == 0 && var.xres == 800 &&
	    var.yres == 600, "mode set to 800x600");
	ioctl(fd, FBIOGET_FSCREENINFO, &fix);

	uint32_t *px = mmap(NULL, fix.smem_len, PROT_READ | PROT_WRITE,
	    MAP_SHARED, fd, 0);
	CHECK(px != MAP_FAILED, "mmap of the frame buffer");
	CHECK(mmap(NULL, fix.smem_len + (1 << 20), PROT_READ, MAP_SHARED, fd,
	    0) == MAP_FAILED, "a mapping past video memory is refused");

	con = open("/dev/console", O_RDWR | O_NOCTTY);
	CHECK(ioctl(con, KDSETMODE, KD_GRAPHICS) == 0 &&
	    ioctl(con, KDGETMODE, &mode) == 0 && mode == KD_GRAPHICS,
	    "console in graphics mode");
	/* A gradient with a white frame. */
	for (unsigned y = 0; y < var.yres; y++)
		for (unsigned x = 0; x < var.xres; x++)
			px[y * fix.line_length / 4 + x] =
			    (x < 4 || y < 4 || x >= var.xres - 4 ||
			    y >= var.yres - 4) ? 0xffffff :
			    (x * 255 / var.xres) << 16 | (y * 255 / var.yres) << 8 |
			    0x80;
	CHECK(px[100 * fix.line_length / 4 + 100] ==
	    ((100u * 255 / 800) << 16 | (100u * 255 / 600) << 8 | 0x80),
	    "pixels read back");
	if (argc > 1)
		sleep(atoi(argv[1]));	/* time to take a screenshot */
	CHECK(ioctl(con, KDSETMODE, KD_TEXT) == 0 &&
	    ioctl(con, KDGETMODE, &mode) == 0 && mode == KD_TEXT,
	    "back to text mode");
	CHECK(ioctl(con, KDSETMODE, 7) < 0 && errno == EINVAL,
	    "bad KDSETMODE: EINVAL");

	/* Closing the console in graphics mode returns it to text. */
	ioctl(con, KDSETMODE, KD_GRAPHICS);
	close(con);
	con = open("/dev/console", O_RDWR | O_NOCTTY);
	CHECK(ioctl(con, KDGETMODE, &mode) == 0 && mode == KD_TEXT,
	    "closing the console leaves graphics mode");
	return DONE();
}
