///////////////////////////////////////////////////////////////////////////////
// Compact printf implementation specialized for the fixed format strings used
// by this firmware. Numeric, string, character, width, precision, zero-padding,
// and space-padding behavior matches the original tiny printf implementation
// for those format strings.
///////////////////////////////////////////////////////////////////////////////

#include "printf.h"

#include <stdbool.h>
#include <stdint.h>
#include <limits.h>

typedef struct {
	char  *buffer;
	size_t count;
	size_t position;
} buffer_output_t;

static void buffer_output(char character, void *arg)
{
	buffer_output_t *out = (buffer_output_t *)arg;

	if ((out->position + 1U) < out->count)
		out->buffer[out->position] = character;
	out->position++;
}

static void function_output(char character, void *arg)
{
	void (*out)(char character, void *arg) = ((void **)arg)[0];
	out(character, ((void **)arg)[1]);
}

static void putchar_output(char character, void *arg)
{
	(void)arg;
	_putchar(character);
}

static void output_repeat(void (*out)(char, void *), void *arg, char character, unsigned int count)
{
	while (count-- != 0U)
		out(character, arg);
}

static unsigned int output_string(void (*out)(char, void *), void *arg, const char *string,
                                  unsigned int width, int precision, bool left_align)
{
	unsigned int length = 0;

	if (string == NULL)
		string = "(null)";

	while (string[length] != '\0' && (precision < 0 || length < (unsigned int)precision))
		length++;

	if (!left_align && width > length)
		output_repeat(out, arg, ' ', width - length);

	for (unsigned int i = 0; i < length; i++)
		out(string[i], arg);

	if (left_align && width > length)
		output_repeat(out, arg, ' ', width - length);

	return width > length ? width : length;
}

static unsigned int output_number(void (*out)(char, void *), void *arg, uint32_t value,
                                  unsigned int base, bool negative, bool space_positive,
                                  bool uppercase, unsigned int width, int precision,
                                  bool zero_padding, bool left_align)
{
	char digits[11];  // enough for a 32-bit octal value
	unsigned int length = 0;
	unsigned int digit_count;
	unsigned int sign_length;
	unsigned int total_length;
	const char digit_base = uppercase ? 'A' : 'a';

	do {
		const uint32_t digit = value % base;
		digits[length++] = (char)((digit < 10U) ? ('0' + digit) : (digit_base + digit - 10U));
		value /= base;
	} while (value != 0U);

	digit_count = (!left_align && precision >= 0 && (unsigned int)precision > length) ? (unsigned int)precision : length;
	sign_length = (negative || space_positive) ? 1U : 0U;
	total_length = digit_count + sign_length;

	if (!left_align && !(zero_padding && precision < 0) && width > total_length)
		output_repeat(out, arg, ' ', width - total_length);

	if (negative)
		out('-', arg);
	else if (space_positive)
		out(' ', arg);

	if (!left_align && zero_padding && precision < 0 && width > total_length)
		output_repeat(out, arg, '0', width - total_length);

	while (digit_count-- > length)
		out('0', arg);

	while (length-- != 0U)
		out(digits[length], arg);

	if (left_align && width > total_length)
		output_repeat(out, arg, ' ', width - total_length);

	return width > total_length ? width : total_length;
}

static int vformat(void (*out)(char, void *), void *arg, const char *format, va_list va)
{
	unsigned int written = 0;

	while (*format != '\0') {
		bool zero_padding = false;
		bool left_align = false;
		bool space_positive = false;
		unsigned int width = 0;
		int precision = -1;
		char conversion;

		if (*format != '%') {
			out(*format++, arg);
			written++;
			continue;
		}

		format++;
		if (*format == '%') {
			out(*format++, arg);
			written++;
			continue;
		}

		for (;;) {
			if (*format == '0')
				zero_padding = true;
			else if (*format == '-')
				left_align = true;
			else if (*format == ' ')
				space_positive = true;
			else
				break;
			format++;
		}

		if (*format == '*') {
			const int w = va_arg(va, int);
			if (w < 0) {
				left_align = true;
				width = (unsigned int)-w;
			} else {
				width = (unsigned int)w;
			}
			format++;
		} else {
			while (*format >= '0' && *format <= '9')
				width = (width * 10U) + (unsigned int)(*format++ - '0');
		}

		if (*format == '.') {
			format++;
			precision = 0;
			if (*format == '*') {
				precision = va_arg(va, int);
				format++;
			} else {
				while (*format >= '0' && *format <= '9')
					precision = (precision * 10) + (*format++ - '0');
			}
			if (precision < 0)
				precision = 0;
		}

		// On the ARM EABI used here, char/short/int/long arguments smaller than
		// or equal to machine word size are passed in the same word slot. Long
		// long and floating point remain unsupported, as in the original firmware
		// configuration.
		while (*format == 'h' || *format == 'l' || *format == 'j' || *format == 'z' || *format == 't')
			format++;

		conversion = *format != '\0' ? *format++ : '\0';

		switch (conversion) {
		case 'c': {
			const char c = (char)va_arg(va, int);
			if (!left_align && width > 1U)
				output_repeat(out, arg, ' ', width - 1U);
			out(c, arg);
			if (left_align && width > 1U)
				output_repeat(out, arg, ' ', width - 1U);
			written += width > 1U ? width : 1U;
			break;
		}

		case 's': {
			const char *s = va_arg(va, const char *);
			written += output_string(out, arg, s, width, precision, left_align);
			break;
		}

		case 'd':
		case 'i': {
			const int value = va_arg(va, int);
			const bool negative = value < 0;
			const uint32_t magnitude = negative ? (0U - (uint32_t)value) : (uint32_t)value;
			written += output_number(out, arg, magnitude, 10U, negative, space_positive, false,
			                         width, precision, zero_padding, left_align);
			break;
		}

		case 'u':
		case 'o':
		case 'x':
		case 'X': {
			const uint32_t value = va_arg(va, uint32_t);
			const unsigned int base = conversion == 'u' ? 10U : (conversion == 'o' ? 8U : 16U);
			written += output_number(out, arg, value, base, false, false, conversion == 'X',
			                         width, precision, zero_padding, left_align);
			break;
		}

		case 'p': {
			const uintptr_t value = (uintptr_t)va_arg(va, void *);
			written += output_number(out, arg, value, 16U, false, false, true,
			                         sizeof(void *) * 2U, precision, true, left_align);
			break;
		}

		default:
			if (conversion != '\0') {
				out(conversion, arg);
				written++;
			}
			break;
		}
	}

	return (int)written;
}

int vsnprintf_(char *buffer, size_t count, const char *format, va_list va)
{
	buffer_output_t out = { buffer, count, 0 };
	const int result = vformat(buffer_output, &out, format, va);

	if (count != 0U)
		buffer[out.position < count ? out.position : count - 1U] = '\0';

	return result;
}

int snprintf_(char *buffer, size_t count, const char *format, ...)
{
	va_list va;
	va_start(va, format);
	const int result = vsnprintf_(buffer, count, format, va);
	va_end(va);
	return result;
}

int sprintf_(char *buffer, const char *format, ...)
{
	va_list va;
	va_start(va, format);
	const int result = vsnprintf_(buffer, (size_t)-1, format, va);
	va_end(va);
	return result;
}

int fctprintf(void (*out)(char character, void *arg), void *arg, const char *format, ...)
{
	void *out_args[2] = { (void *)out, arg };
	va_list va;
	va_start(va, format);
	const int result = vformat(function_output, out_args, format, va);
	va_end(va);
	return result;
}

int vprintf_(const char *format, va_list va)
{
	return vformat(putchar_output, NULL, format, va);
}

int printf_(const char *format, ...)
{
	va_list va;
	va_start(va, format);
	const int result = vprintf_(format, va);
	va_end(va);
	return result;
}
