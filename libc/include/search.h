/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef _SEARCH_H
#define _SEARCH_H

#include <bits/cdefs.h>
__BEGIN_DECLS

#include <stddef.h>

/* Hash table */
typedef enum { FIND, ENTER } ACTION;
typedef struct entry {
	char	*key;
	void	*data;
} ENTRY;

int hcreate(size_t nel);
void hdestroy(void);
ENTRY *hsearch(ENTRY item, ACTION action);

/* Binary search trees */
typedef enum { preorder, postorder, endorder, leaf } VISIT;

void *tdelete(const void *restrict key, void **restrict rootp,
    int (*compar)(const void *, const void *));
void *tfind(const void *key, void *const *rootp,
    int (*compar)(const void *, const void *));
void *tsearch(const void *key, void **rootp,
    int (*compar)(const void *, const void *));
void twalk(const void *root,
    void (*action)(const void *node, VISIT order, int level));
void tdestroy(void *root, void (*freenode)(void *));	/* glibc */

/* Linear search */
void *lfind(const void *key, const void *base, size_t *nelp, size_t width,
    int (*compar)(const void *, const void *));
void *lsearch(const void *key, void *base, size_t *nelp, size_t width,
    int (*compar)(const void *, const void *));

/* Doubly linked queues */
void insque(void *element, void *pred);
void remque(void *element);

__END_DECLS

#endif
