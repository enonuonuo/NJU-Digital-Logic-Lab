#include "dma.h"
#include "timer.h"
#include "music.h"

#define DMA_BASE        0x00900000u
#define DMA_CONTROL     (*(volatile unsigned int *)(DMA_BASE + 0x00u))
#define DMA_MODE        (*(volatile unsigned int *)(DMA_BASE + 0x04u))
#define DMA_SOURCE      (*(volatile unsigned int *)(DMA_BASE + 0x08u))
#define DMA_DESTINATION (*(volatile unsigned int *)(DMA_BASE + 0x0cu))
#define DMA_LENGTH      (*(volatile unsigned int *)(DMA_BASE + 0x10u))
#define DMA_OUTPUT      (*(volatile unsigned int *)(DMA_BASE + 0x14u))
#define DMA_FILL        (*(volatile unsigned int *)(DMA_BASE + 0x18u))
#define DMA_STATUS      (*(volatile unsigned int *)(DMA_BASE + 0x1cu))
#define DMA_CYCLES      (*(volatile unsigned int *)(DMA_BASE + 0x20u))
#define DMA_READ_COUNT  (*(volatile unsigned int *)(DMA_BASE + 0x24u))
#define DMA_WRITE_COUNT (*(volatile unsigned int *)(DMA_BASE + 0x28u))
#define DMA_DEBUG       (*(volatile unsigned int *)(DMA_BASE + 0x2cu))
#define DMA_READ_ADDR   (*(volatile unsigned int *)(DMA_BASE + 0x30u))
#define DMA_SOURCE_LEFT (*(volatile unsigned int *)(DMA_BASE + 0x34u))
#define DMA_OUTPUT_LEFT (*(volatile unsigned int *)(DMA_BASE + 0x38u))

#define DDR_STATUS      (*(volatile unsigned int *)0x00500000u)
#define CACHE_INVALIDATE (*(volatile unsigned int *)0x0050000cu)
#define DDR_WINDOW      0x10000000u
#define DDR_SIZE        0x08000000u

void dma_invalidate_cache(void)
{
    CACHE_INVALIDATE = 1u;
}

unsigned int dma_cpu_address_to_offset(unsigned int address)
{
    return address - DDR_WINDOW;
}

unsigned int dma_status(void)
{
    return DMA_STATUS;
}

unsigned int dma_cycles(void)
{
    return DMA_CYCLES;
}

unsigned int dma_bytes_read(void)
{
    return DMA_READ_COUNT;
}

unsigned int dma_bytes_written(void)
{
    return DMA_WRITE_COUNT;
}

unsigned int dma_debug(void)
{
    return DMA_DEBUG;
}

unsigned int dma_read_address(void)
{
    return DMA_READ_ADDR;
}

unsigned int dma_source_remaining(void)
{
    return DMA_SOURCE_LEFT;
}

unsigned int dma_output_remaining(void)
{
    return DMA_OUTPUT_LEFT;
}

static int range_valid(unsigned int offset, unsigned int length)
{
    return offset < DDR_SIZE && length <= DDR_SIZE - offset;
}

int dma_start(unsigned int mode, unsigned int source_offset,
              unsigned int destination_offset, unsigned int input_length,
              unsigned int output_length, unsigned int fill_value)
{
    unsigned int produced = mode == DMA_MODE_RLE ? output_length : input_length;

    if ((DDR_STATUS & 1u) == 0u)
        return DMA_NO_DDR;
    if ((DMA_STATUS & DMA_STATUS_BUSY) != 0u)
        return DMA_BUSY;
    if (mode > DMA_MODE_RLE || input_length == 0u || produced == 0u ||
        (mode == DMA_MODE_RLE && output_length == 0u) ||
        (destination_offset & 3u) != 0u ||
        !range_valid(destination_offset, produced) ||
        (mode != DMA_MODE_FILL && !range_valid(source_offset, input_length)))
        return DMA_BAD_ARG;

    DMA_MODE = mode;
    DMA_SOURCE = source_offset;
    DMA_DESTINATION = destination_offset;
    DMA_LENGTH = input_length;
    DMA_OUTPUT = output_length;
    DMA_FILL = fill_value;
    DMA_CONTROL = 1u;
    return DMA_OK;
}

int dma_wait(unsigned int timeout_ms)
{
    unsigned int start = timer_read_ms();
    unsigned int status;

    while (((status = DMA_STATUS) & DMA_STATUS_BUSY) != 0u) {
        /* Full-screen DMA can outlive the 42 ms external-audio FIFO.  Service
           PCM only: running the UI or MP3 decoder here would re-enter graphics. */
        music_audio_tick();
        if (timer_read_ms() - start >= timeout_ms)
            return DMA_TIMEOUT;
    }
    dma_invalidate_cache();
    return (status & DMA_STATUS_ERROR) != 0u ? DMA_ERROR : DMA_OK;
}
