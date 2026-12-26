/* HOST_CMAKE=-DHOST_ALIGN=ON: lists the reads and writes at addresses their type doesn't allow. A PC
 * and qemu do them, the console's processor stops at those of floats (xSDK's docs/PITFALLS.md).
 * GCC's -fsanitize=alignment calls this; its own library isn't needed. Each place is told once. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

struct type { uint16_t kind, info; char name[]; };
struct mismatch { struct { const char *file; uint32_t line, column; } at; const struct type *type; uint8_t log_align, access; };

void __ubsan_handle_type_mismatch_v1(struct mismatch *m, uintptr_t address)
{
	static const char *const kinds[] = { "read", "write", "reference", "member", "call", "constructor", "cast", "cast" };
	const char *file = strstr(m->at.file, "src_rebuild/");

	if (m->at.line == 0)
		return;
	fprintf(stderr, "align: %s:%u:%u %s of %s, at %lX\n", file ? file : m->at.file, (unsigned)m->at.line, (unsigned)m->at.column,
		m->access < 8 ? kinds[m->access] : "?", m->type->name, (unsigned long)address);
	m->at.line = 0;
}
