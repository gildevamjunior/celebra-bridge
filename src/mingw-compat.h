/* SPDX-License-Identifier: GPL-2.0-or-later. Intrinsecos do MSVC usados pelo libobs e ausentes no MinGW. */
#pragma once
#if defined(_WIN32) && !defined(_MSC_VER)
static inline int __iso_volatile_load32(const volatile int *p) { return __atomic_load_n(p, __ATOMIC_ACQUIRE); }
static inline char __iso_volatile_load8(const volatile char *p) { return __atomic_load_n(p, __ATOMIC_ACQUIRE); }
#endif
