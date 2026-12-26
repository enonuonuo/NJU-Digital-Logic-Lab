module graphics_renderer (
    input  wire        pclk,
    input  wire        reset,

    input  wire [9:0]  h_addr,
    input  wire [9:0]  v_addr,
    input  wire        valid,
    input  wire        hsync_in,
    input  wire        vsync_in,

    output wire [16:0] pixel_addr,
    input  wire [7:0]  pixel_data,

    output wire [11:0] vga_data,
    output reg         hsync,
    output reg         vsync
);

    // Each framebuffer pixel is displayed as a 2x2 VGA pixel block.
    wire [8:0] pixel_x = h_addr[9:1];
    wire [8:0] pixel_y = v_addr[9:1];

    // Row base = y * 320 = y * 256 + y * 64.
    wire [16:0] row_base = {pixel_y, 8'b0} +
                           {2'b0, pixel_y, 6'b0};

    assign pixel_addr = valid
                      ? row_base + {8'b0, pixel_x}
                      : 17'd0;

    // Delay the control signals by the same single BRAM read cycle.
    reg active_d1;

    always @(posedge pclk) begin
        if (reset) begin
            active_d1 <= 1'b0;
            hsync     <= 1'b1;
            vsync     <= 1'b1;
        end else begin
            active_d1 <= valid;
            hsync     <= hsync_in;
            vsync     <= vsync_in;
        end
    end

    // RGB332 -> RGB444 by replicating the most significant bits.
    // pixel_data, active_d1, hsync and vsync now describe the same pixel.
    assign vga_data = active_d1
                    ? {
                        pixel_data[7:5], pixel_data[7],
                        pixel_data[4:2], pixel_data[4],
                        pixel_data[1:0], pixel_data[1:0]
                      }
                    : 12'h000;

endmodule
