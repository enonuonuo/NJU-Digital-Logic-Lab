/* Static DDR-backed allocation for the Helix decoder (no malloc required). */
#include "coder.h"

#define MP3_DDR_SECTION __attribute__((section(".mp3_bss"), aligned(4)))

static MP3DecInfo decoder_info MP3_DDR_SECTION;
static FrameHeader frame_header MP3_DDR_SECTION;
static SideInfo side_info MP3_DDR_SECTION;
static ScaleFactorInfo scale_factor_info MP3_DDR_SECTION;
static HuffmanInfo huffman_info MP3_DDR_SECTION;
static DequantInfo dequant_info MP3_DDR_SECTION;
static IMDCTInfo imdct_info MP3_DDR_SECTION;
static SubbandInfo subband_info MP3_DDR_SECTION;

static void clear_buffer(void *buffer, int bytes)
{
    unsigned char *output = (unsigned char *)buffer;
    int index;

    for (index = 0; index < bytes; index++)
        output[index] = 0u;
}

MP3DecInfo *AllocateBuffers(void)
{
    clear_buffer(&decoder_info, (int)sizeof(decoder_info));
    clear_buffer(&frame_header, (int)sizeof(frame_header));
    clear_buffer(&side_info, (int)sizeof(side_info));
    clear_buffer(&scale_factor_info, (int)sizeof(scale_factor_info));
    clear_buffer(&huffman_info, (int)sizeof(huffman_info));
    clear_buffer(&dequant_info, (int)sizeof(dequant_info));
    clear_buffer(&imdct_info, (int)sizeof(imdct_info));
    clear_buffer(&subband_info, (int)sizeof(subband_info));

    decoder_info.FrameHeaderPS = &frame_header;
    decoder_info.SideInfoPS = &side_info;
    decoder_info.ScaleFactorInfoPS = &scale_factor_info;
    decoder_info.HuffmanInfoPS = &huffman_info;
    decoder_info.DequantInfoPS = &dequant_info;
    decoder_info.IMDCTInfoPS = &imdct_info;
    decoder_info.SubbandInfoPS = &subband_info;
    return &decoder_info;
}

void FreeBuffers(MP3DecInfo *info)
{
    (void)info;
}
