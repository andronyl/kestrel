/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * /dev/fb0: a linear frame buffer on the Bochs graphics adapter (BGA).
 *
 * BGA is the "DISPI" interface of the Bochs VGA BIOS, emulated by QEMU's
 * standard VGA and by VirtualBox's VBoxVGA adapter.  Mode setting is a
 * handful of 16-bit registers behind I/O ports 0x1ce/0x1cf; the frame
 * buffer itself is PCI BAR 0.
 *
 * The adapter shows the frame buffer only while the console is in graphics
 * mode (KDSETMODE, see dev/vga.c).  Until then a mode set through
 * FBIOPUT_VSCREENINFO is remembered and applied when the switch happens,
 * and the screen stays in VGA text mode.
 */
#include <pci.h>
#include <proc.h>
#include <tty.h>
#include <vfs.h>
#include <x86.h>

#include <abi/fb.h>

#define DISPI_INDEX		0x1ce
#define DISPI_DATA		0x1cf

#define DISPI_ID		0
#define DISPI_XRES		1
#define DISPI_YRES		2
#define DISPI_BPP		3
#define DISPI_ENABLE		4
#define DISPI_BANK		5
#define DISPI_VIRT_WIDTH	6
#define DISPI_VIRT_HEIGHT	7
#define DISPI_X_OFFSET		8
#define DISPI_Y_OFFSET		9

#define DISPI_ID0		0xb0c0
#define DISPI_ENABLED		0x01
#define DISPI_GETCAPS		0x02
#define DISPI_LFB_ENABLED	0x40

#define DEFAULT_XRES		1024
#define DEFAULT_YRES		768

static struct {
	bool		present;
	bool		shown;		/* console is in graphics mode */
	uintptr_t	lfb;		/* physical address */
	size_t		vram;		/* bytes */
	uint16_t	max_xres, max_yres;
	struct fb_var_screeninfo var;
} fb;

static void dispi_write(uint16_t reg, uint16_t val)
{
	outw(DISPI_INDEX, reg);
	outw(DISPI_DATA, val);
}

static uint16_t dispi_read(uint16_t reg)
{
	outw(DISPI_INDEX, reg);
	return inw(DISPI_DATA);
}

static size_t line_length(const struct fb_var_screeninfo *v)
{
	return v->xres_virtual * (v->bits_per_pixel / 8);
}

/* Fill in the colour layout for a depth; false if it is unsupported. */
static bool set_format(struct fb_var_screeninfo *v)
{
	memset(&v->red, 0, 4 * sizeof(struct fb_bitfield));
	switch (v->bits_per_pixel) {
	case 32:
		v->transp = (struct fb_bitfield){ 24, 8, 0 };
		/* fall through */
	case 24:
		v->red = (struct fb_bitfield){ 16, 8, 0 };
		v->green = (struct fb_bitfield){ 8, 8, 0 };
		v->blue = (struct fb_bitfield){ 0, 8, 0 };
		return true;
	case 16:
		v->red = (struct fb_bitfield){ 11, 5, 0 };
		v->green = (struct fb_bitfield){ 5, 6, 0 };
		v->blue = (struct fb_bitfield){ 0, 5, 0 };
		return true;
	default:
		return false;
	}
}

static void program(void)
{
	const struct fb_var_screeninfo *v = &fb.var;

	dispi_write(DISPI_ENABLE, 0);
	dispi_write(DISPI_XRES, v->xres);
	dispi_write(DISPI_YRES, v->yres);
	dispi_write(DISPI_BPP, v->bits_per_pixel);
	dispi_write(DISPI_VIRT_WIDTH, v->xres_virtual);
	dispi_write(DISPI_VIRT_HEIGHT, v->yres_virtual);
	dispi_write(DISPI_ENABLE, DISPI_ENABLED | DISPI_LFB_ENABLED);
	dispi_write(DISPI_X_OFFSET, v->xoffset);
	dispi_write(DISPI_Y_OFFSET, v->yoffset);
}

/* Called by the console when it enters or leaves graphics mode. */
void fb_show(bool on)
{
	if (!fb.present || fb.shown == on)
		return;
	fb.shown = on;
	if (on)
		program();
	else
		dispi_write(DISPI_ENABLE, 0);
}

bool fb_present(void)
{
	return fb.present;
}

static int check_var(struct fb_var_screeninfo *v)
{
	if (v->xres < 320 || v->yres < 200 ||
	    v->xres > fb.max_xres || v->yres > fb.max_yres ||
	    !set_format(v))
		return -EINVAL;
	/* BGA wants the width a multiple of 8 pixels. */
	v->xres = ALIGN_DOWN(v->xres, 8);
	v->xres_virtual = MAX(ALIGN_UP(v->xres_virtual, 8), v->xres);
	v->yres_virtual = MAX(v->yres_virtual, v->yres);
	if (v->xres_virtual > fb.max_xres ||
	    (uint64_t)line_length(v) * v->yres_virtual > fb.vram)
		return -EINVAL;
	if (v->xoffset + v->xres > v->xres_virtual ||
	    v->yoffset + v->yres > v->yres_virtual)
		v->xoffset = v->yoffset = 0;
	v->grayscale = v->nonstd = 0;
	v->height = v->width = 0;
	v->accel_flags = 0;
	v->vmode = FB_VMODE_NONINTERLACED;
	v->rotate = 0;
	return 0;
}

static int fb_ioctl(struct file *f, unsigned long req, void *arg)
{
	struct fb_var_screeninfo v;
	(void)f;

	switch (req) {
	case FBIOGET_VSCREENINFO:
		return copy_to_user(arg, &fb.var, sizeof(fb.var));
	case FBIOPUT_VSCREENINFO: {
		int err = copy_from_user(&v, arg, sizeof(v));
		if (err)
			return err;
		if ((err = check_var(&v)) != 0)
			return err;
		if ((v.activate & FB_ACTIVATE_MASK) != FB_ACTIVATE_TEST) {
			fb.var = v;
			if (fb.shown)
				program();
		}
		return copy_to_user(arg, &v, sizeof(v));
	}
	case FBIOGET_FSCREENINFO: {
		struct fb_fix_screeninfo fix;
		memset(&fix, 0, sizeof(fix));
		memcpy(fix.id, "BGA", 4);
		fix.smem_start = fb.lfb;
		fix.smem_len = fb.vram;
		fix.type = FB_TYPE_PACKED_PIXELS;
		fix.visual = FB_VISUAL_TRUECOLOR;
		fix.xpanstep = 8;
		fix.ypanstep = 1;
		fix.line_length = line_length(&fb.var);
		return copy_to_user(arg, &fix, sizeof(fix));
	}
	case FBIOPAN_DISPLAY: {
		int err = copy_from_user(&v, arg, sizeof(v));
		if (err)
			return err;
		if (v.xoffset + fb.var.xres > fb.var.xres_virtual ||
		    v.yoffset + fb.var.yres > fb.var.yres_virtual)
			return -EINVAL;
		fb.var.xoffset = ALIGN_DOWN(v.xoffset, 8);
		fb.var.yoffset = v.yoffset;
		if (fb.shown) {
			dispi_write(DISPI_X_OFFSET, fb.var.xoffset);
			dispi_write(DISPI_Y_OFFSET, fb.var.yoffset);
		}
		return 0;
	}
	case FBIOBLANK:
		return 0;
	default:
		/* No palette: the visual is always true colour. */
		return -EINVAL;
	}
}

static int fb_mmap(struct file *f, off_t off, size_t len, uintptr_t *phys)
{
	(void)f;
	if (off < 0 || (uint64_t)off + len > ALIGN_UP(fb.vram, PAGE_SIZE))
		return -EINVAL;
	*phys = fb.lfb + off;
	return 0;
}

static int fb_open(struct inode *ino, struct file *f)
{
	(void)ino, (void)f;
	return fb.present ? 0 : -ENXIO;
}

const struct file_ops fb_fops = {
	.open = fb_open,
	.ioctl = fb_ioctl,
	.mmap = fb_mmap,
};

/* Size a memory BAR by writing all ones and reading back the mask. */
static size_t bar_size(const struct pci_dev *d, int n)
{
	uint8_t reg = 0x10 + 4 * n;
	uint32_t old = pci_read(d, reg);

	pci_write(d, reg, 0xffffffff);
	uint32_t mask = pci_read(d, reg) & ~0xfu;
	pci_write(d, reg, old);
	return mask ? ~mask + 1 : 0;
}

void fb_init(void)
{
	struct pci_dev d;

	if (!pci_find(0x1234, 0x1111, &d) &&	/* QEMU, Bochs */
	    !pci_find(0x80ee, 0xbeef, &d))	/* VirtualBox */
		return;
	if (dispi_read(DISPI_ID) < DISPI_ID0)
		return;
	fb.lfb = pci_bar(&d, 0);
	fb.vram = bar_size(&d, 0);
	if (!fb.lfb || fb.vram < (1u << 20))
		return;

	/* With GETCAPS set, the resolution registers read as maxima. */
	dispi_write(DISPI_ENABLE, DISPI_GETCAPS);
	fb.max_xres = dispi_read(DISPI_XRES);
	fb.max_yres = dispi_read(DISPI_YRES);
	dispi_write(DISPI_ENABLE, 0);
	if (fb.max_xres < 640 || fb.max_yres < 480) {
		fb.max_xres = 1600;
		fb.max_yres = 1200;
	}

	fb.var = (struct fb_var_screeninfo){
		.xres = DEFAULT_XRES, .yres = DEFAULT_YRES,
		.xres_virtual = DEFAULT_XRES, .yres_virtual = DEFAULT_YRES,
		.bits_per_pixel = 32,
	};
	if (check_var(&fb.var) != 0)
		return;
	fb.present = true;
	printk("fb0: BGA, %zu KiB at %08x, up to %ux%u\n", fb.vram / 1024,
	    (unsigned)fb.lfb, fb.max_xres, fb.max_yres);
}
