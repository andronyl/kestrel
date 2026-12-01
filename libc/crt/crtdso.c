/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * Linked into every program and shared library: the handle that C++
 * static destructors are registered under (__cxa_atexit), one per
 * module, and the call that runs them when a library goes away.
 */
void *__dso_handle __attribute__((visibility("hidden"))) = &__dso_handle;
