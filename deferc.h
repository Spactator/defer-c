
#ifndef DEFERC_MONITOR_H
#define DEFERC_MONITOR_H

#ifndef __GNUC__
#warning "deferc uses gnu-like assembly codes"
#error "you should try rewrite all assembly code manually on your compiler's style"
#endif

#ifdef __cplusplus
#warning "use RAII instead"
#endif

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define __DEFERC_NULLPTR 0x0
#define __DEFERC_DEINITOR(name) void (*name)(void*)

#if defined(__x86_64__) || defined(_M_X64)
#define __DEFERC_GET_STACK_BASE(ptr)                                                       \
	void* __DEFERC_PROTECTED_##ptr##__;                                                    \
	__asm__ __volatile__("mov %%rbp, %0" : "=r"(__DEFERC_PROTECTED_##ptr##__))
#elif defined(__aarch64__) || defined(_M_ARM64)
#define __DEFERC_GET_STACK_BASE(ptr)                                                       \
	void* __DEFERC_PROTECTED_##ptr##__;                                                    \
	__asm__ __volatile__("mov %0, x29" : "=r"(__DEFERC_PROTECTED_##ptr##__))
#else
#error "unsupported arch."
#endif

#define __DEFERC_GET_STACK_BASE_NAME(name) __DEFERC_PROTECTED_##name##__

static unsigned int deferc_hash(void* ptr) {
	unsigned int code;
	unsigned long long v = (unsigned long long) ptr;
	v = v >> 3;
	v = (v >> 19) | (v << 45);
	v ^= (unsigned long long) ptr;
	v ^= (v >> 13);
	v = ~((v << 37) | (v >> 27));
	code = (unsigned int) (v & 0xffffffff) ^ (unsigned int) ((v >> 32) & 0xffffffff);
	code = (code << 7) | (code >> 25);
	return code;
}

typedef struct __deferc_monitor_element __deferc_monitor_element;
struct __deferc_monitor_element {
	void* object;
	__DEFERC_DEINITOR(deinit);
	unsigned int rbp_hash;
};

struct __deferc_monitor_stack {
	__deferc_monitor_element* base;
	__deferc_monitor_element* top;
	unsigned int size;
};
static struct __deferc_monitor_stack __deferc_monitor_table = { __DEFERC_NULLPTR,
																__DEFERC_NULLPTR,
																0 };

static inline void deferc_monitor_delete_section() {
	free(__deferc_monitor_table.base);
	__deferc_monitor_table.base = __DEFERC_NULLPTR;
	__deferc_monitor_table.top = __DEFERC_NULLPTR;
}

static bool deferc_monitor_borrow_size() {
	if (!__deferc_monitor_table.base)
		return false;
	unsigned int new_size = __deferc_monitor_table.size + (__deferc_monitor_table.size / 2);
	__deferc_monitor_element* new_base = (__deferc_monitor_element*) realloc(
		__deferc_monitor_table.base, new_size * sizeof(__deferc_monitor_element));
	if (!new_base)
		return false;
	__deferc_monitor_table.base = new_base;
	__deferc_monitor_table.top = new_base + __deferc_monitor_table.size;
	__deferc_monitor_table.size += __deferc_monitor_table.size / 2;
	return true;
}

static bool deferc_monitor_push_object(void* ptr, __DEFERC_DEINITOR(fn),
									   unsigned int hash) {
	if (!__deferc_monitor_table.base) {
		__deferc_monitor_table.base =
			(__deferc_monitor_element*) malloc(16 * sizeof(__deferc_monitor_element));
		if (!__deferc_monitor_table.base)
			return false;
		__deferc_monitor_table.top = __deferc_monitor_table.base + 1;
		__deferc_monitor_table.size = 16;
		__deferc_monitor_table.base->object = ptr;
		__deferc_monitor_table.base->deinit = fn;
		__deferc_monitor_table.base->rbp_hash = hash;
		return true;
	}
	if (__deferc_monitor_table.top - __deferc_monitor_table.base
		>= __deferc_monitor_table.size) {
		if (!deferc_monitor_borrow_size())
			return false;
	}
	__deferc_monitor_table.top->object = ptr;
	__deferc_monitor_table.top->deinit = fn;
	__deferc_monitor_table.top->rbp_hash = hash;
	__deferc_monitor_table.top++;
	return true;
}

static void deferc_monitor_pop_scope(unsigned int hash) {
	if (!__deferc_monitor_table.base
		|| __deferc_monitor_table.top == __deferc_monitor_table.base)
		return;
	__deferc_monitor_element* ptr = __deferc_monitor_table.top - 1;
	while (ptr->rbp_hash == hash) {
		if (!ptr->object) {
			if (ptr == __deferc_monitor_table.base)
				goto end_reached_buttom;
			ptr--;
			continue;
		}
		// free(ptr->object);
		ptr->deinit(ptr->object);
		if (ptr == __deferc_monitor_table.base)
			goto end_reached_buttom;
		ptr--;
	}
	__deferc_monitor_table.top = ptr + 1;
	return;
end_reached_buttom:
	__deferc_monitor_table.top = ptr;
	return;
}

static bool deferc_monitor_target_free(void* target, unsigned int hash) {
	if (!__deferc_monitor_table.base
		|| __deferc_monitor_table.top == __deferc_monitor_table.base)
		return false;
	__deferc_monitor_element* ptr = __deferc_monitor_table.top - 1;
	while (ptr->rbp_hash == hash) {
		if (ptr->object != target) {
			if (ptr == __deferc_monitor_table.base)
				return false;
			ptr--;
			continue;
		}
		if (!ptr->object)
			return true;
		// free(ptr->object);
		ptr->deinit(ptr->object);
		ptr->object = __DEFERC_NULLPTR;
		return true;
	}
	return false;
}

#define DEFERC_REGIST(ptr, fn)                                                             \
	do {                                                                                   \
		__DEFERC_GET_STACK_BASE(rbp);                                                      \
		if (!deferc_monitor_push_object(                                                   \
				ptr, fn, deferc_hash(__DEFERC_GET_STACK_BASE_NAME(rbp))))                  \
			fprintf(stderr,                                                                \
					"error when pushing element [%p] %p",                                  \
					__DEFERC_GET_STACK_BASE_NAME(rbp),                                     \
					ptr);                                                                  \
	} while (0)

#define DEFERC_REGISTRAW(ptr)                                                              \
	do {                                                                                   \
		__DEFERC_GET_STACK_BASE(rbp);                                                      \
		if (!deferc_monitor_push_object(                                                   \
				ptr, free, deferc_hash(__DEFERC_GET_STACK_BASE_NAME(rbp))))                \
			fprintf(stderr,                                                                \
					"error when pushing element [%p] %p",                                  \
					__DEFERC_GET_STACK_BASE_NAME(rbp),                                     \
					ptr);                                                                  \
	} while (0)

#define DEFERC_CLEAN()                                                                     \
	do {                                                                                   \
		__DEFERC_GET_STACK_BASE(rbp);                                                      \
		deferc_monitor_pop_scope(deferc_hash(__DEFERC_GET_STACK_BASE_NAME(rbp)));          \
	} while (0)

#define DEFERC_RELEASE(ptr)                                                                \
	do {                                                                                   \
		__DEFERC_GET_STACK_BASE(rbp);                                                      \
		if (!deferc_monitor_target_free(ptr,                                               \
										deferc_hash(__DEFERC_GET_STACK_BASE_NAME(rbp))))   \
			fprintf(stderr,                                                                \
					"error when releasing current [%p] %p",                                \
					__DEFERC_GET_STACK_BASE_NAME(rbp),                                     \
					ptr);                                                                  \
		ptr = __DEFERC_NULLPTR;                                                            \
	} while (0)

#undef __DEFERC_NULLPTR
#undef __DEFERC_DEINITOR

#endif