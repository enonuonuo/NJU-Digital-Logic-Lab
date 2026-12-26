unsigned int __mulsi3(unsigned int a, unsigned int b) {
    unsigned int res = 0;
    while (a) {
        if (a & 1) res += b;
        a >>= 1;
        b <<= 1;
    }
    return res;
}

unsigned int __umodsi3(unsigned int a, unsigned int b) {
    unsigned int bit = 1;
    unsigned int res = 0;

    while (b < a && bit && !(b & (1UL << 31))) {
        b <<= 1;
        bit <<= 1;
    }
    while (bit) {
        if (a >= b) {
            a -= b;
            res |= bit;
        }
        bit >>= 1;
        b >>= 1;
    }
    return a;
}

unsigned int __udivsi3(unsigned int a, unsigned int b) {
    unsigned int bit = 1;
    unsigned int res = 0;

    while (b < a && bit && !(b & (1UL << 31))) {
        b <<= 1;
        bit <<= 1;
    }
    while (bit) {
        if (a >= b) {
            a -= b;
            res |= bit;
        }
        bit >>= 1;
        b >>= 1;
    }
    return res;
}

int __divsi3(int a, int b) {
    unsigned int dividend = (unsigned int)a;
    unsigned int divisor = (unsigned int)b;
    unsigned int quotient;

    if (a < 0)
        dividend = 0u - dividend;
    if (b < 0)
        divisor = 0u - divisor;

    quotient = __udivsi3(dividend, divisor);

    if ((a < 0) != (b < 0))
        quotient = 0u - quotient;

    return (int)quotient;
}

int __modsi3(int a, int b) {
    unsigned int dividend = (unsigned int)a;
    unsigned int divisor = (unsigned int)b;
    unsigned int remainder;

    if (a < 0)
        dividend = 0u - dividend;
    if (b < 0)
        divisor = 0u - divisor;

    remainder = __umodsi3(dividend, divisor);

    if (a < 0)
        remainder = 0u - remainder;

    return (int)remainder;
}
