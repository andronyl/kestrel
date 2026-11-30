/* SPDX-License-Identifier: BSD-2-Clause */
#include <libgen.h>
#include <string.h>

char *basename(char *path)
{
	size_t len;

	if (!path || !*path)
		return ".";
	len = strlen(path);
	while (len > 1 && path[len - 1] == '/')
		path[--len] = '\0';
	char *slash = strrchr(path, '/');
	return slash && slash[1] ? slash + 1 : path;
}

char *dirname(char *path)
{
	size_t len;

	if (!path || !*path)
		return ".";
	len = strlen(path);
	while (len > 1 && path[len - 1] == '/')
		len--;
	while (len > 0 && path[len - 1] != '/')
		len--;
	if (len == 0)
		return ".";
	while (len > 1 && path[len - 1] == '/')
		len--;
	path[len] = '\0';
	return path;
}
