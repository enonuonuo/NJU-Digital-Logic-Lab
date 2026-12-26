#include "uart_stream.h"

#define UART_STREAM_CONTROL (*(volatile unsigned int *)0x00700000u)
#define UART_STREAM_DATA    (*(volatile unsigned int *)0x00700004u)
#define UART_STREAM_STATUS  (*(volatile unsigned int *)0x00700008u)
#define UART_STREAM_TX      (*(volatile unsigned int *)0x0070000cu)

void uart_stream_begin(void)
{
    UART_STREAM_CONTROL = 0u;
    UART_STREAM_CONTROL = 1u;

    /* Tell the host that the command-line parser has finished and the binary
       loader is running.  Without this acknowledgement, a fixed host delay
       can consume the AV12/RLV2 magic as command input on a busy system. */
    while ((UART_STREAM_TX & 1u) == 0u) {
    }
    UART_STREAM_TX = (unsigned int)'B';
}

void uart_stream_end(void)
{
    UART_STREAM_CONTROL = 0u;
}

unsigned int uart_stream_pending(void)
{
    return UART_STREAM_STATUS & 0x1ffu;
}

int uart_stream_overflowed(void)
{
    return (UART_STREAM_STATUS & 0x200u) != 0u;
}

int uart_stream_read(unsigned char *data)
{
    if (uart_stream_pending() == 0u)
        return 0;

    *data = (unsigned char)UART_STREAM_DATA;
    return 1;
}
