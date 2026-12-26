#include "sys.h"
#include "mtest.h"

/* Direct RV32M encodings in the standard a0/a1 C ABI registers. */
__asm__(
    ".text\n"
    ".globl hw_mul\n"
    "hw_mul: .word 0x02b50533\n"
    "ret\n"
    ".globl hw_mulh\n"
    "hw_mulh: .word 0x02b51533\n"
    "ret\n"
    ".globl hw_mulhsu\n"
    "hw_mulhsu: .word 0x02b52533\n"
    "ret\n"
    ".globl hw_mulhu\n"
    "hw_mulhu: .word 0x02b53533\n"
    "ret\n"
    ".globl hw_div\n"
    "hw_div: .word 0x02b54533\n"
    "ret\n"
    ".globl hw_divu\n"
    "hw_divu: .word 0x02b55533\n"
    "ret\n"
    ".globl hw_rem\n"
    "hw_rem: .word 0x02b56533\n"
    "ret\n"
    ".globl hw_remu\n"
    "hw_remu: .word 0x02b57533\n"
    "ret\n"
    ".globl hw_mul_add\n"
    "hw_mul_add: .word 0x02b50533\n"
    ".word 0x00b50533\n"
    "ret\n"
    ".globl hw_div_add\n"
    "hw_div_add: .word 0x02b54533\n"
    ".word 0x00b50533\n"
    "ret\n"
    ".globl hw_div_load\n"
    "hw_div_load: .word 0x00052503\n"
    ".word 0x0005a583\n"
    ".word 0x02b54533\n"
    "ret\n"
);

unsigned int hw_mul(unsigned int a, unsigned int b);
unsigned int hw_mulh(unsigned int a, unsigned int b);
unsigned int hw_mulhsu(unsigned int a, unsigned int b);
unsigned int hw_mulhu(unsigned int a, unsigned int b);
unsigned int hw_div(unsigned int a, unsigned int b);
unsigned int hw_divu(unsigned int a, unsigned int b);
unsigned int hw_rem(unsigned int a, unsigned int b);
unsigned int hw_remu(unsigned int a, unsigned int b);
unsigned int hw_mul_add(unsigned int a, unsigned int b);
unsigned int hw_div_add(unsigned int a, unsigned int b);
unsigned int hw_div_load(const unsigned int *a, const unsigned int *b);

struct m_test_vector {
    unsigned int a;
    unsigned int b;
    unsigned int mul;
    unsigned int mulh;
    unsigned int mulhsu;
    unsigned int mulhu;
    unsigned int div;
    unsigned int divu;
    unsigned int rem;
    unsigned int remu;
};

static const struct m_test_vector vectors[] = {
    {0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0xffffffffu, 0xffffffffu, 0x00000000u, 0x00000000u},
    {0x00000007u, 0x00000009u, 0x0000003fu, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000007u, 0x00000007u},
    {0xffffffffu, 0x00000002u, 0xfffffffeu, 0xffffffffu, 0xffffffffu, 0x00000001u, 0x00000000u, 0x7fffffffu, 0xffffffffu, 0x00000001u},
    {0xffffffffu, 0xffffffffu, 0x00000001u, 0x00000000u, 0xffffffffu, 0xfffffffeu, 0x00000001u, 0x00000001u, 0x00000000u, 0x00000000u},
    {0x80000000u, 0x00000002u, 0x00000000u, 0xffffffffu, 0xffffffffu, 0x00000001u, 0xc0000000u, 0x40000000u, 0x00000000u, 0x00000000u},
    {0x80000000u, 0xffffffffu, 0x80000000u, 0x00000000u, 0x80000000u, 0x7fffffffu, 0x80000000u, 0x00000000u, 0x00000000u, 0x80000000u},
    {0x80000000u, 0x80000000u, 0x00000000u, 0x40000000u, 0xc0000000u, 0x40000000u, 0x00000001u, 0x00000001u, 0x00000000u, 0x00000000u},
    {0x7fffffffu, 0x7fffffffu, 0x00000001u, 0x3fffffffu, 0x3fffffffu, 0x3fffffffu, 0x00000001u, 0x00000001u, 0x00000000u, 0x00000000u},
    {0x7fffffffu, 0xffffffffu, 0x80000001u, 0xffffffffu, 0x7ffffffeu, 0x7ffffffeu, 0x80000001u, 0x00000000u, 0x00000000u, 0x7fffffffu},
    {0x12345678u, 0x9abcdef0u, 0x242d2080u, 0xf8cc93d6u, 0x0b00ea4eu, 0x0b00ea4eu, 0x00000000u, 0x00000000u, 0x12345678u, 0x12345678u},
    {0xdeadbeefu, 0xcafebabeu, 0x88cf5b62u, 0x06e631ceu, 0xe593f0bdu, 0xb092ab7bu, 0x00000000u, 0x00000001u, 0xdeadbeefu, 0x13af0431u},
    {0x00000007u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0xffffffffu, 0xffffffffu, 0x00000007u, 0x00000007u}
};

static int check_value(unsigned int got, unsigned int expected,
                       unsigned int vector, unsigned int operation)
{
    if (got == expected)
        return 1;

    putstr("mtest FAIL: vector ");
    putuint(vector);
    putstr(", operation ");
    putuint(operation);
    putstr(", got ");
    putuint(got);
    putstr(", expected ");
    putuint(expected);
    putch('\n');
    return 0;
}

void mtest_run(void)
{
    unsigned int index;
    unsigned int checks = 0;
    const struct m_test_vector *vector;

    for (index = 0; index < sizeof(vectors) / sizeof(vectors[0]); index++) {
        vector = &vectors[index];

        if (!check_value(hw_mul(vector->a, vector->b), vector->mul, index, 0u))
            return;
        if (!check_value(hw_mulh(vector->a, vector->b), vector->mulh, index, 1u))
            return;
        if (!check_value(hw_mulhsu(vector->a, vector->b), vector->mulhsu, index, 2u))
            return;
        if (!check_value(hw_mulhu(vector->a, vector->b), vector->mulhu, index, 3u))
            return;
        if (!check_value(hw_div(vector->a, vector->b), vector->div, index, 4u))
            return;
        if (!check_value(hw_divu(vector->a, vector->b), vector->divu, index, 5u))
            return;
        if (!check_value(hw_rem(vector->a, vector->b), vector->rem, index, 6u))
            return;
        if (!check_value(hw_remu(vector->a, vector->b), vector->remu, index, 7u))
            return;

        // Dependent ALU operations check MEM-to-EX forwarding after RV32M.
        if (!check_value(hw_mul_add(vector->a, vector->b),
                         vector->mul + vector->b, index, 8u))
            return;
        if (!check_value(hw_div_add(vector->a, vector->b),
                         vector->div + vector->b, index, 9u))
            return;
        if (!check_value(hw_div_load(&vector->a, &vector->b),
                         vector->div, index, 10u))
            return;

        checks += 11u;
    }

    putstr("mtest PASS: ");
    putuint(checks);
    putstr(" RV32M checks\n");
}
