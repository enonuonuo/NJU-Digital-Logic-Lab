`timescale 1ns / 1ps

module tb_graphics_1k;
    reg pclk = 1'b0;
    reg reset = 1'b1;
    wire [9:0] h_addr;
    wire [9:0] v_addr;
    wire valid;
    wire hsync_raw;
    wire vsync_raw;
    wire [11:0] unused_rgb;
    wire [11:0] vga_data;
    wire hsync;
    wire vsync;

    wire [31:0] araddr;
    wire arvalid;
    reg [7:0] beat = 8'd0;
    reg [9:0] burst = 10'd0;
    reg active = 1'b0;
    wire arready = !active;
    wire rvalid = active;
    wire rlast = active && beat == 8'd255;
    wire rready;
    wire [31:0] rdata = 32'h5a000000 | ({22'd0, burst} << 12) |
                        {24'd0, beat};

    integer errors = 0;
    integer active_pixels = 0;
    integer completed_bursts = 0;
    reg count_frame = 1'b1;
    reg [31:0] expected_word;
    reg [7:0] expected_pixel;
    reg [11:0] expected_rgb;
    reg [9:0] previous_h = 10'd0;
    reg [9:0] previous_v = 10'd0;
    reg previous_valid = 1'b0;

    always #7.692 pclk = ~pclk;

    vga_ctrl timing (
        .pclk(pclk), .reset(reset), .vga_data(vga_data),
        .h_addr(h_addr), .v_addr(v_addr), .hsync(hsync_raw),
        .vsync(vsync_raw), .valid(valid),
        .vga_r(unused_rgb[11:8]), .vga_g(unused_rgb[7:4]),
        .vga_b(unused_rgb[3:0])
    );

    graphics_ddr_renderer renderer (
        .pclk(pclk), .reset(reset), .h_addr(h_addr), .v_addr(v_addr),
        .valid(valid), .hsync_in(hsync_raw), .vsync_in(vsync_raw),
        .framebuffer_base(32'h00800000),
        .m_axi_araddr(araddr), .m_axi_arvalid(arvalid),
        .m_axi_arready(arready), .m_axi_rdata(rdata),
        .m_axi_rlast(rlast), .m_axi_rvalid(rvalid),
        .m_axi_rready(rready), .vga_data(vga_data),
        .hsync(hsync), .vsync(vsync)
    );

    always @(posedge pclk) begin
        if (reset) begin
            active <= 1'b0;
            beat <= 8'd0;
            burst <= 10'd0;
        end else begin
            if (arvalid && arready) begin
                if (araddr !== (32'h00800000 + ({22'd0, burst} << 10))) begin
                    $display("FAIL: burst %0d address %08x", burst, araddr);
                    errors = errors + 1;
                end
                active <= 1'b1;
                beat <= 8'd0;
            end
            if (rvalid && rready) begin
                if (beat == 8'd255) begin
                    if (!rlast) begin
                        $display("FAIL: missing RLAST at line %0d", burst);
                        errors = errors + 1;
                    end
                    active <= 1'b0;
                    completed_bursts = completed_bursts + 1;
                    burst <= burst + 1'b1;
                end else begin
                    if (rlast) begin
                        $display("FAIL: early RLAST at line %0d beat %0d",
                                 burst, beat);
                        errors = errors + 1;
                    end
                    beat <= beat + 1'b1;
                end
            end
        end
    end

    // The counter advances at a rising edge while the synchronous line-buffer
    // output still represents the preceding coordinate. Compare that saved
    // coordinate at each falling edge to check all 786432 displayed pixels.
    always @(negedge pclk) begin
        if (reset) begin
            previous_valid = 1'b0;
        end else begin
            if (previous_valid && count_frame) begin
                expected_word = 32'h5a000000 |
                                ({22'd0, previous_v} << 12) |
                                {24'd0, previous_h[9:2]};
                case (previous_h[1:0])
                    2'd0: expected_pixel = expected_word[7:0];
                    2'd1: expected_pixel = expected_word[15:8];
                    2'd2: expected_pixel = expected_word[23:16];
                    default: expected_pixel = expected_word[31:24];
                endcase
                expected_rgb = {
                    expected_pixel[7:5], expected_pixel[7],
                    expected_pixel[4:2], expected_pixel[4],
                    expected_pixel[1:0], expected_pixel[1:0]
                };
                if (vga_data !== expected_rgb) begin
                    if (errors < 20)
                        $display("FAIL: pixel (%0d,%0d) got=%03x expected=%03x",
                                 previous_h, previous_v, vga_data, expected_rgb);
                    errors = errors + 1;
                end
                active_pixels = active_pixels + 1;
                if (previous_h == 10'd1023 && previous_v == 10'd767)
                    count_frame = 1'b0;
            end
            previous_h = h_addr;
            previous_v = v_addr;
            previous_valid = valid;
        end
    end

    initial begin
        repeat (8) @(posedge pclk);
        reset = 1'b0;
        repeat (1090000) @(posedge pclk);
        if (active_pixels != 786432) begin
            $display("FAIL: active pixels=%0d expected=786432", active_pixels);
            errors = errors + 1;
        end
        if (completed_bursts != 768) begin
            $display("FAIL: scanline bursts=%0d expected=768", completed_bursts);
            errors = errors + 1;
        end
        if (errors == 0)
            $display("PASS: 1024x768 timing, 768x1024-byte bursts, all pixels");
        else
            $display("FAIL: %0d 1K graphics checks", errors);
        $finish;
    end
endmodule
