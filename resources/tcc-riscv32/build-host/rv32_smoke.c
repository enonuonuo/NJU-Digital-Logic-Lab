int global_value = 5;

int add(int a, int b)
{
    return a + b;
}

int fib(int n)
{
    if (n < 2)
        return n;
    return fib(n - 1) + fib(n - 2);
}

int main(void)
{
    return add(global_value, fib(6));
}
