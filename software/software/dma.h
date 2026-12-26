#ifndef LAB12_DMA_H
#define LAB12_DMA_H

#define DMA_MODE_COPY 0u
#define DMA_MODE_FILL 1u
#define DMA_MODE_RLE  2u

#define DMA_OK       0
#define DMA_BUSY     1
#define DMA_ERROR    2
#define DMA_TIMEOUT  3
#define DMA_BAD_ARG  4
#define DMA_NO_DDR   5

#define DMA_STATUS_BUSY  1u
#define DMA_STATUS_DONE  2u
#define DMA_STATUS_ERROR 4u

/* Addresses are DDR-local offsets, not CPU 0x10000000-window addresses. */
int dma_start(unsigned int mode, unsigned int source_offset,
              unsigned int destination_offset, unsigned int input_length,
              unsigned int output_length, unsigned int fill_value);
unsigned int dma_status(void);
unsigned int dma_cycles(void);
unsigned int dma_bytes_read(void);
unsigned int dma_bytes_written(void);
unsigned int dma_debug(void);
unsigned int dma_read_address(void);
unsigned int dma_source_remaining(void);
unsigned int dma_output_remaining(void);
int dma_wait(unsigned int timeout_ms);
void dma_invalidate_cache(void);
unsigned int dma_cpu_address_to_offset(unsigned int address);

#endif
