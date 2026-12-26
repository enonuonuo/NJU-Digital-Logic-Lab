#ifndef LAB12_UART_STREAM_H
#define LAB12_UART_STREAM_H

void uart_stream_begin(void);
void uart_stream_end(void);
int uart_stream_read(unsigned char *data);
unsigned int uart_stream_pending(void);
int uart_stream_overflowed(void);

#endif
