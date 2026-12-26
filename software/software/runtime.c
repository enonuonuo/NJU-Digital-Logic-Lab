/* Minimal freestanding C runtime routines used by GCC-generated code. */

void *memcpy(void *destination, const void *source, unsigned int size)
{
    unsigned char *out = (unsigned char *)destination;
    const unsigned char *in = (const unsigned char *)source;
    unsigned int index;

    for (index = 0u; index < size; index++)
        out[index] = in[index];

    return destination;
}

void *memmove(void *destination, const void *source, unsigned int size)
{
    unsigned char *out = (unsigned char *)destination;
    const unsigned char *in = (const unsigned char *)source;
    unsigned int index;

    if (out < in) {
        for (index = 0u; index < size; index++)
            out[index] = in[index];
    } else if (out > in) {
        for (index = size; index != 0u; index--)
            out[index - 1u] = in[index - 1u];
    }

    return destination;
}

void *memset(void *destination, int value, unsigned int size)
{
    unsigned char *out = (unsigned char *)destination;
    unsigned int index;

    for (index = 0u; index < size; index++)
        out[index] = (unsigned char)value;

    return destination;
}

unsigned int strlen(const char *text)
{
    unsigned int length = 0u;

    while (text[length] != '\0')
        length++;

    return length;
}
