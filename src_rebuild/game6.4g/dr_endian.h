#ifndef DR_ENDIAN_H
#define DR_ENDIAN_H

// [A] After dr2endian.h of the Driver 2 port.
// The game's files, saves included, are little-endian. Big-endian hosts (Xbox 360) swap them
// right after reading and before writing; on little-endian hosts this is plain fread / fwrite.
//
// A layout describes one record, an optional count before each letter:
//   'b' bytes (kept), 'h' 16 bits, 'i' 32 bits (int or float), anything else is ignored.
// e.g. ReadLE(&bounds, sizeof(ROADBOUNDS), n, fp, "4i 4b"). It must cover the whole record.
//
// GetLE16/32 and SetLE16/32 access a little-endian value in a byte buffer, aligned or not.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static inline unsigned int GetLE16(const void *data)
{
	const unsigned char *p = (const unsigned char *)data;

	return p[0] | p[1] << 8;
}

static inline unsigned int GetLE32(const void *data)
{
	const unsigned char *p = (const unsigned char *)data;

	return p[0] | p[1] << 8 | p[2] << 16 | (unsigned int)p[3] << 24;
}

static inline void SetLE16(void *data, unsigned int value)
{
	unsigned char *p = (unsigned char *)data;

	p[0] = value;
	p[1] = value >> 8;
}

static inline void SetLE32(void *data, unsigned int value)
{
	SetLE16(data, value);
	SetLE16((unsigned char *)data + 2, value >> 16);
}

#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__

static inline void SwapLE16(void *data, int count)
{
	unsigned char *p = (unsigned char *)data;

	for (; count > 0; count--, p += 2)
	{
		unsigned char t = p[0];
		p[0] = p[1];
		p[1] = t;
	}
}

static inline void SwapLE32(void *data, int count)
{
	unsigned char *p = (unsigned char *)data;

	for (; count > 0; count--, p += 4)
	{
		unsigned char t = p[0];
		p[0] = p[3];
		p[3] = t;
		t = p[1];
		p[1] = p[2];
		p[2] = t;
	}
}

// size: of a record, checked against the layout
static inline void SwapLEFields(void *data, int size, int count, const char *layout)
{
	unsigned char *p = (unsigned char *)data;
	unsigned char *record;
	const char *f;
	int n;

	for (; count > 0; count--)
	{
		record = p;
		n = 0;

		for (f = layout; *f; f++)
		{
			if (*f >= '0' && *f <= '9')
			{
				n = n * 10 + *f - '0';
				continue;
			}

			if (n == 0)
				n = 1;

			if (*f == 'b')
				p += n;
			else if (*f == 'h')
			{
				SwapLE16(p, n);
				p += 2 * n;
			}
			else if (*f == 'i')
			{
				SwapLE32(p, n);
				p += 4 * n;
			}

			n = 0;
		}

		if (p - record != size)
		{
			fprintf(stderr, "SwapLEFields: \"%s\" is %d bytes, not %d\n", layout, (int)(p - record), size);
			abort();
		}
	}
}

#else

#define SwapLE16(data, count)						((void)0)
#define SwapLE32(data, count)						((void)0)
#define SwapLEFields(data, size, count, layout)		((void)0)

#endif

// Reads count records; returns the number read, as fread
static inline int ReadLE(void *data, int size, int count, FILE *fp, const char *layout)
{
	int read = (int)fread(data, size, count, fp);

	SwapLEFields(data, size, read, layout);
	return read;
}

// Writes count records; they are little-endian in memory only during the call
static inline int WriteLE(void *data, int size, int count, FILE *fp, const char *layout)
{
	int written;

	SwapLEFields(data, size, count, layout);
	written = (int)fwrite(data, size, count, fp);
	SwapLEFields(data, size, count, layout);
	return written;
}

// layouts used in several files
#define CAR_DATA_LAYOUT		"4b 9h 2b 3i 13i 4i 4i 16b 16i 4i 4i 4h 11i 6i 2i h 2b 2b 2b 2h"

#define BITMAPINFOHEADER_LAYOUT		"3i 2h 6i"

#endif // DR_ENDIAN_H
