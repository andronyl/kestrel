/* SPDX-License-Identifier: BSD-2-Clause */
/* Loaded by the "dynamic" test with dlopen(); not linked against. */
int plugin_answer(void);
int plugin_tls_bump(void);

int plugin_value = 41;
int plugin_ready;
__thread int plugin_tls = 7;

static void __attribute__((constructor)) setup(void)
{
	plugin_ready = 1;
}

int plugin_answer(void)
{
	return plugin_value + plugin_ready;
}

int plugin_tls_bump(void)
{
	return ++plugin_tls;
}
