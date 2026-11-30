/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * Frame buffer device interface.  The structures and ioctl numbers are
 * those of the Linux fbdev API, which X servers and other programs that
 * draw to a frame buffer already speak.
 */
#ifndef _ABI_FB_H
#define _ABI_FB_H

#include <abi/types.h>

#define FBIOGET_VSCREENINFO	0x4600
#define FBIOPUT_VSCREENINFO	0x4601
#define FBIOGET_FSCREENINFO	0x4602
#define FBIOGETCMAP		0x4604
#define FBIOPUTCMAP		0x4605
#define FBIOPAN_DISPLAY		0x4606
#define FBIOBLANK		0x4611

#define FB_TYPE_PACKED_PIXELS	0
#define FB_VISUAL_TRUECOLOR	2
#define FB_ACTIVATE_NOW		0
#define FB_ACTIVATE_TEST	2
#define FB_ACTIVATE_MASK	15
#define FB_VMODE_NONINTERLACED	0

struct fb_bitfield {
	__k_uint32	offset;
	__k_uint32	length;
	__k_uint32	msb_right;
};

struct fb_var_screeninfo {
	__k_uint32	xres, yres;
	__k_uint32	xres_virtual, yres_virtual;
	__k_uint32	xoffset, yoffset;
	__k_uint32	bits_per_pixel;
	__k_uint32	grayscale;
	struct fb_bitfield red, green, blue, transp;
	__k_uint32	nonstd;
	__k_uint32	activate;
	__k_uint32	height, width;		/* in mm; 0 if unknown */
	__k_uint32	accel_flags;
	__k_uint32	pixclock;
	__k_uint32	left_margin, right_margin;
	__k_uint32	upper_margin, lower_margin;
	__k_uint32	hsync_len, vsync_len;
	__k_uint32	sync;
	__k_uint32	vmode;
	__k_uint32	rotate;
	__k_uint32	colorspace;
	__k_uint32	reserved[4];
};

struct fb_fix_screeninfo {
	char		id[16];
	unsigned long	smem_start;
	__k_uint32	smem_len;
	__k_uint32	type;
	__k_uint32	type_aux;
	__k_uint32	visual;
	__k_uint16	xpanstep, ypanstep, ywrapstep;
	__k_uint32	line_length;
	unsigned long	mmio_start;
	__k_uint32	mmio_len;
	__k_uint32	accel;
	__k_uint16	capabilities;
	__k_uint16	reserved[2];
};

struct fb_cmap {
	__k_uint32	start, len;
	__k_uint16	*red, *green, *blue, *transp;
};

/* Console display mode (KDSETMODE on the console): text or graphics. */
#define KDSETMODE	0x4b3a
#define KDGETMODE	0x4b3b
#define KD_TEXT		0
#define KD_GRAPHICS	1

#endif
