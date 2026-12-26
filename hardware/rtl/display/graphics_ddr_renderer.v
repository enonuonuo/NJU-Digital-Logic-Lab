`timescale 1ns / 1ps

module graphics_ddr_renderer (
    input  wire        pclk,
    input  wire        reset,

    input  wire [9:0]  h_addr,
    input  wire [9:0]  v_addr,
    input  wire        valid,
    input  wire        hsync_in,
    input  wire        vsync_in,

    input  wire [31:0] framebuffer_base,

    output reg  [31:0] m_axi_araddr,
    output reg         m_axi_arvalid,
    input  wire        m_axi_arready,
    input  wire [31:0] m_axi_rdata,
    input  wire        m_axi_rlast,
    input  wire        m_axi_rvalid,
    output wire        m_axi_rready,

    output wire [11:0] vga_data,
    output reg         hsync,
    output reg         vsync
);
    localparam [1:0] STATE_IDLE = 2'd0;
    localparam [1:0] STATE_ADDR = 2'd1;
    localparam [1:0] STATE_DATA = 2'd2;

    // Two 1024-byte scanline buffers.  Each AXI beat writes four RGB332 pixels.
    reg [31:0] line_buffer0 [0:255];
    reg [31:0] line_buffer1 [0:255];

    reg [1:0]  state;
    reg [9:0]  fetch_line;
    reg [7:0]  beat_index;
    reg [1:0]  bank_ready;

    // The CPU changes this infrequently. Synchronize it and latch it only in
    // vertical blanking so a frame never mixes addresses from two buffers.
    reg [31:0] framebuffer_base_meta;
    reg [31:0] framebuffer_base_sync;
    reg [31:0] active_framebuffer_base;

    always @(posedge pclk) begin
        if (reset) begin
            framebuffer_base_meta <= 32'h00800000;
            framebuffer_base_sync <= 32'h00800000;
        end else begin
            framebuffer_base_meta <= framebuffer_base;
            framebuffer_base_sync <= framebuffer_base_meta;
        end
    end

    assign m_axi_rready = (state == STATE_DATA);

    // Lines zero and one are prefetched during vertical sync.  At the end of
    // displayed line N, line N+2 replaces the buffer that is no longer used.
    always @(posedge pclk) begin
        if (reset) begin
            state          <= STATE_IDLE;
            fetch_line     <= 10'd0;
            beat_index     <= 8'd0;
            bank_ready     <= 2'b00;
            m_axi_araddr   <= 32'b0;
            m_axi_arvalid  <= 1'b0;
            active_framebuffer_base <= 32'h00800000;
        end else if (!vsync_in) begin
            active_framebuffer_base <= framebuffer_base_sync;
            state          <= STATE_ADDR;
            fetch_line     <= 10'd0;
            beat_index     <= 8'd0;
            bank_ready     <= 2'b00;
            m_axi_arvalid  <= 1'b0;
        end else begin
            case (state)
                STATE_ADDR: begin
                    m_axi_araddr <= active_framebuffer_base +
                                    {12'd0, fetch_line, 10'b0};
                    m_axi_arvalid <= 1'b1;
                    if (m_axi_arvalid && m_axi_arready) begin
                        m_axi_arvalid <= 1'b0;
                        beat_index    <= 8'd0;
                        state         <= STATE_DATA;
                    end
                end

                STATE_DATA: begin
                    if (m_axi_rvalid && m_axi_rready) begin
                        if (fetch_line[0])
                            line_buffer1[beat_index] <= m_axi_rdata;
                        else
                            line_buffer0[beat_index] <= m_axi_rdata;

                        if (m_axi_rlast || beat_index == 8'd255) begin
                            bank_ready[fetch_line[0]] <= 1'b1;
                            if (fetch_line == 10'd0) begin
                                // Prefetch the second initial scanline.
                                fetch_line <= 10'd1;
                                bank_ready[1] <= 1'b0;
                                state <= STATE_ADDR;
                            end else begin
                                state <= STATE_IDLE;
                            end
                        end else begin
                            beat_index <= beat_index + 1'b1;
                        end
                    end
                end

                default: begin
                    m_axi_arvalid <= 1'b0;
                end
            endcase

            if (valid && h_addr == 10'd1023 && v_addr < 10'd766 &&
                state == STATE_IDLE) begin
                fetch_line <= v_addr + 10'd2;
                bank_ready[v_addr[0]] <= 1'b0;
                beat_index <= 8'd0;
                state <= STATE_ADDR;
            end
        end
    end

    // A synchronous 32-bit read plus a registered byte lane forms the pixel
    // pipeline.  hsync/vsync and active video are delayed by the same cycle.
    reg [31:0] pixel_word;
    reg [1:0]  pixel_lane;
    reg        active_d1;
    reg        ready_d1;

    always @(posedge pclk) begin
        if (reset) begin
            pixel_word <= 32'b0;
            pixel_lane <= 2'b0;
            active_d1  <= 1'b0;
            ready_d1   <= 1'b0;
            hsync      <= 1'b1;
            vsync      <= 1'b1;
        end else begin
            if (v_addr[0])
                pixel_word <= line_buffer1[h_addr[9:2]];
            else
                pixel_word <= line_buffer0[h_addr[9:2]];

            pixel_lane <= h_addr[1:0];
            active_d1  <= valid;
            ready_d1   <= bank_ready[v_addr[0]];
            hsync      <= hsync_in;
            vsync      <= vsync_in;
        end
    end

    reg [7:0] selected_pixel;
    always @(*) begin
        case (pixel_lane)
            2'd0: selected_pixel = pixel_word[7:0];
            2'd1: selected_pixel = pixel_word[15:8];
            2'd2: selected_pixel = pixel_word[23:16];
            default: selected_pixel = pixel_word[31:24];
        endcase
    end

    assign vga_data = (active_d1 && ready_d1)
                    ? {
                        selected_pixel[7:5], selected_pixel[7],
                        selected_pixel[4:2], selected_pixel[4],
                        selected_pixel[1:0], selected_pixel[1:0]
                      }
                    : 12'h000;

endmodule
