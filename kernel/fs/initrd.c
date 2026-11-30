/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * Populate the root file system from a POSIX ustar archive passed by the
 * boot loader as a module.
 */
#include <proc.h>
#include <vfs.h>

#define BLOCK	512

struct ustar_header {
	char name[100];
	char mode[8];
	char uid[8];
	char gid[8];
	char size[12];
	char mtime[12];
	char chksum[8];
	char typeflag;
	char linkname[100];
	char magic[6];
	char version[2];
	char uname[32];
	char gname[32];
	char devmajor[8];
	char devminor[8];
	char prefix[155];
	char pad[12];
};

_Static_assert(sizeof(struct ustar_header) == BLOCK, "bad ustar header");

static uint32_t octal(const char *s, size_t n)
{
	uint32_t v = 0;

	for (; n && *s == ' '; s++, n--)
		;
	for (; n && *s >= '0' && *s <= '7'; s++, n--)
		v = v * 8 + (*s - '0');
	return v;
}

static bool checksum_ok(const struct ustar_header *h)
{
	const unsigned char *p = (const unsigned char *)h;
	uint32_t sum = 0;

	for (size_t i = 0; i < BLOCK; i++)
		sum += (i >= 148 && i < 156) ? ' ' : p[i];
	return sum == octal(h->chksum, sizeof(h->chksum));
}

/* Build "/prefix/name" with any leading "./" removed. */
static void full_path(const struct ustar_header *h, char *out, size_t size)
{
	char name[101], prefix[156];
	const char *n = name;

	memcpy(name, h->name, 100);
	name[100] = '\0';
	memcpy(prefix, h->prefix, 155);
	prefix[155] = '\0';

	if (prefix[0])
		snprintf(out, size, "/%s/%s", prefix, name);
	else {
		while (n[0] == '.' && n[1] == '/')
			n += 2;
		snprintf(out, size, "/%s", n);
	}
	/* Directories are stored with a trailing slash. */
	size_t len = strlen(out);
	while (len > 1 && out[len - 1] == '/')
		out[--len] = '\0';
}

static void set_owner(const char *path, const struct ustar_header *h)
{
	struct inode *ino;

	if (vfs_lookup(path, 0, &ino) == 0) {
		ino->uid = octal(h->uid, sizeof(h->uid));
		ino->gid = octal(h->gid, sizeof(h->gid));
		ino->mtime.tv_sec = octal(h->mtime, sizeof(h->mtime));
		iput(ino);
	}
}

static int extract_file(const char *path, mode_t mode, const void *data,
    size_t size)
{
	struct file *f;
	int err = vfs_open(path, O_WRONLY | O_CREAT | O_TRUNC, mode, &f);

	if (err)
		return err;
	ssize_t n = file_write(f, data, size);
	file_put(f);
	return n < 0 ? n : 0;
}

void initrd_unpack(struct inode *root, const void *data, size_t size)
{
	const char *p = data;
	const char *end = p + size;
	char *path = kmalloc(PATH_MAX);
	unsigned files = 0;
	(void)root;

	if (!path)
		panic("initrd: out of memory");

	while (p + BLOCK <= end) {
		const struct ustar_header *h = (const void *)p;
		if (h->name[0] == '\0')
			break;
		if (memcmp(h->magic, "ustar", 5) != 0 || !checksum_ok(h)) {
			printk("initrd: bad header at offset %u\n",
			    (unsigned)(p - (const char *)data));
			break;
		}

		uint32_t fsize = octal(h->size, sizeof(h->size));
		mode_t mode = octal(h->mode, sizeof(h->mode)) & 07777;
		const char *body = p + BLOCK;
		int err = 0;

		if (body + fsize > end) {
			printk("initrd: truncated archive\n");
			break;
		}
		full_path(h, path, PATH_MAX);

		switch (h->typeflag) {
		case '0':
		case '\0':
			err = extract_file(path, mode, body, fsize);
			files++;
			break;
		case '5':
			if (strcmp(path, "/") == 0)
				break;
			err = vfs_mknod(path, S_IFDIR | mode, 0);
			if (err == -EEXIST)
				err = 0;
			break;
		case '2': {
			char target[101];
			memcpy(target, h->linkname, 100);
			target[100] = '\0';
			err = vfs_symlink(target, path);
			break;
		}
		case '1': {
			char target[102];
			target[0] = '/';
			memcpy(target + 1, h->linkname, 100);
			target[101] = '\0';
			err = vfs_link(target, path);
			break;
		}
		default:
			printk("initrd: %s: unsupported type '%c'\n", path,
			    h->typeflag);
			break;
		}
		if (err)
			printk("initrd: %s: error %d\n", path, err);
		else if (h->typeflag != '2')
			set_owner(path, h);

		p = body + ALIGN_UP(fsize, BLOCK);
	}

	kfree(path);
	printk("initrd: unpacked %u files\n", files);
}
