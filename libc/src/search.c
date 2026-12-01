/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * <search.h>: a hash table (hsearch), binary search trees (tsearch),
 * linear search and queue insertion.
 *
 * The trees are AVL trees, so lookups stay logarithmic however keys
 * arrive.  As POSIX requires, a node pointer points at the stored key
 * pointer, so callers dereference it to get their key back.
 */
#include <errno.h>
#include <search.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

/* --------------------------------------------------------------- trees */

struct node {
	const void	*key;		/* first, as the interface requires */
	struct node	*left, *right;
	int		height;
};

static int height(struct node *n)
{
	return n ? n->height : 0;
}

static void update(struct node *n)
{
	int l = height(n->left), r = height(n->right);

	n->height = (l > r ? l : r) + 1;
}

static struct node *rotate_right(struct node *n)
{
	struct node *l = n->left;

	n->left = l->right;
	l->right = n;
	update(n);
	update(l);
	return l;
}

static struct node *rotate_left(struct node *n)
{
	struct node *r = n->right;

	n->right = r->left;
	r->left = n;
	update(n);
	update(r);
	return r;
}

static struct node *balance(struct node *n)
{
	int bf;

	update(n);
	bf = height(n->left) - height(n->right);
	if (bf > 1) {
		if (height(n->left->left) < height(n->left->right))
			n->left = rotate_left(n->left);
		return rotate_right(n);
	}
	if (bf < -1) {
		if (height(n->right->right) < height(n->right->left))
			n->right = rotate_right(n->right);
		return rotate_left(n);
	}
	return n;
}

static struct node *insert(struct node *n, const void *key,
    int (*cmp)(const void *, const void *), struct node **found)
{
	int c;

	if (!n) {
		n = malloc(sizeof(*n));
		if (n) {
			n->key = key;
			n->left = n->right = NULL;
			n->height = 1;
		}
		*found = n;
		return n;
	}
	c = cmp(key, n->key);
	if (c == 0) {
		*found = n;
		return n;
	}
	if (c < 0)
		n->left = insert(n->left, key, cmp, found);
	else
		n->right = insert(n->right, key, cmp, found);
	return balance(n);
}

void *tsearch(const void *key, void **rootp,
    int (*compar)(const void *, const void *))
{
	struct node *found = NULL;

	if (!rootp)
		return NULL;
	*rootp = insert(*rootp, key, compar, &found);
	return found;
}

void *tfind(const void *key, void *const *rootp,
    int (*compar)(const void *, const void *))
{
	struct node *n;

	if (!rootp)
		return NULL;
	for (n = *rootp; n; ) {
		int c = compar(key, n->key);
		if (c == 0)
			return n;
		n = c < 0 ? n->left : n->right;
	}
	return NULL;
}

/* Detach the smallest node of a subtree, rebalancing on the way up. */
static struct node *remove_min(struct node *n, struct node **min)
{
	if (!n->left) {
		*min = n;
		return n->right;
	}
	n->left = remove_min(n->left, min);
	return balance(n);
}

/*
 * The parent of the deleted node is what tdelete returns: remember the
 * last node passed on the way down that survives.
 */
static struct node *delete(struct node *n, const void *key,
    int (*cmp)(const void *, const void *), struct node *parent,
    struct node **result, bool *deleted)
{
	int c;

	if (!n)
		return NULL;
	c = cmp(key, n->key);
	if (c < 0) {
		n->left = delete(n->left, key, cmp, n, result, deleted);
	} else if (c > 0) {
		n->right = delete(n->right, key, cmp, n, result, deleted);
	} else {
		struct node *l = n->left, *r = n->right, *min;

		*deleted = true;
		*result = parent;
		free(n);
		if (!r)
			return l;
		r = remove_min(r, &min);
		min->left = l;
		min->right = r;
		if (!parent)
			*result = min;
		return balance(min);
	}
	return balance(n);
}

void *tdelete(const void *restrict key, void **restrict rootp,
    int (*compar)(const void *, const void *))
{
	struct node *result = NULL;
	bool deleted = false;

	if (!rootp || !*rootp)
		return NULL;
	*rootp = delete(*rootp, key, compar, NULL, &result, &deleted);
	if (!deleted)
		return NULL;
	/*
	 * Deleting the root leaves no parent; POSIX leaves the value
	 * unspecified then, as long as it is not NULL.
	 */
	return result ? (void *)result : (void *)*rootp ? *rootp : (void *)rootp;
}

static void walk(const struct node *n,
    void (*action)(const void *, VISIT, int), int level)
{
	if (!n->left && !n->right) {
		action(n, leaf, level);
		return;
	}
	action(n, preorder, level);
	if (n->left)
		walk(n->left, action, level + 1);
	action(n, postorder, level);
	if (n->right)
		walk(n->right, action, level + 1);
	action(n, endorder, level);
}

void twalk(const void *root, void (*action)(const void *, VISIT, int))
{
	if (root && action)
		walk(root, action, 0);
}

void tdestroy(void *root, void (*freenode)(void *))
{
	struct node *n = root;

	if (!n)
		return;
	tdestroy(n->left, freenode);
	tdestroy(n->right, freenode);
	if (freenode)
		freenode((void *)n->key);
	free(n);
}

/* ---------------------------------------------------------- hash table */

/* Open addressing with linear probing; the table never grows. */
static ENTRY *table;
static size_t table_size, table_used;

static size_t hash(const char *s)
{
	size_t h = 5381;

	while (*s)
		h = h * 33 + (unsigned char)*s++;
	return h;
}

int hcreate(size_t nel)
{
	size_t size = 16;

	if (table)
		return 0;
	while (size < nel + nel / 4)	/* keep a quarter free */
		size *= 2;
	if (!(table = calloc(size, sizeof(*table))))
		return 0;
	table_size = size;
	table_used = 0;
	return 1;
}

void hdestroy(void)
{
	free(table);
	table = NULL;
	table_size = table_used = 0;
}

ENTRY *hsearch(ENTRY item, ACTION action)
{
	size_t i;

	if (!table) {
		errno = ESRCH;
		return NULL;
	}
	for (i = hash(item.key) & (table_size - 1); table[i].key;
	    i = (i + 1) & (table_size - 1))
		if (strcmp(table[i].key, item.key) == 0)
			return &table[i];
	if (action == FIND) {
		errno = ESRCH;
		return NULL;
	}
	if (table_used + 1 >= table_size) {
		errno = ENOMEM;
		return NULL;
	}
	table[i] = item;
	table_used++;
	return &table[i];
}

/* ------------------------------------------------------ linear search */

void *lfind(const void *key, const void *base, size_t *nelp, size_t width,
    int (*compar)(const void *, const void *))
{
	const char *p = base;

	for (size_t i = 0; i < *nelp; i++, p += width)
		if (compar(key, p) == 0)
			return (void *)p;
	return NULL;
}

void *lsearch(const void *key, void *base, size_t *nelp, size_t width,
    int (*compar)(const void *, const void *))
{
	void *p = lfind(key, base, nelp, width, compar);

	if (p)
		return p;
	p = (char *)base + *nelp * width;
	memcpy(p, key, width);
	(*nelp)++;
	return p;
}

/* -------------------------------------------------------------- queues */

struct qelem {
	struct qelem	*next, *prev;
};

void insque(void *element, void *pred)
{
	struct qelem *e = element, *p = pred;

	if (!p) {
		e->next = e->prev = NULL;
		return;
	}
	e->next = p->next;
	e->prev = p;
	p->next = e;
	if (e->next)
		e->next->prev = e;
}

void remque(void *element)
{
	struct qelem *e = element;

	if (e->next)
		e->next->prev = e->prev;
	if (e->prev)
		e->prev->next = e->next;
}
