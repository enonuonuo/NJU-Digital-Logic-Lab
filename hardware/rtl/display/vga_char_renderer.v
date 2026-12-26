module vga_char_renderer (
    input  wire        pclk,
    input  wire        reset,

    input  wire [9:0]  h_addr,
    input  wire [9:0]  v_addr,
    input  wire        valid,
    input  wire        hsync_in,
    input  wire        vsync_in,

    output wire [11:0] char_addr,
    input  wire [7:0]  char_ascii,

    output wire [11:0] font_addr,
    input  wire [11:0] font_data,

    input  wire [6:0]  cursor_x,
    input  wire [5:0]  cursor_y,
    input  wire        cursor_enable,

    input  wire        display_enable,

    output wire [11:0] vga_data,
    output wire        hsync,
    output wire        vsync
);

    localparam [11:0] COLOR_BLACK = 12'h000;
    localparam [11:0] COLOR_WHITE = 12'hfff;

    reg [6:0] scan_char_x;
    reg [3:0] scan_glyph_col;

    // 48 text rows occupy all 768 visible pixels.  The six-bit row number
    // prevents character memory from repeating when the scan reaches y=512.
    wire [5:0] scan_char_y = v_addr[9:4];
    wire [3:0] scan_glyph_row = v_addr[3:0];

    wire char_pixel_valid = valid &&
                            (h_addr < 10'd630) &&
                            (scan_char_y < 6'd48) &&
                            (scan_char_x < 7'd70);

    // 行基地址 = char_y * 70 = char_y * (64 + 4 + 2)。
    wire [11:0] char_y_ext = {6'b0, scan_char_y};
    wire [11:0] row_base = (char_y_ext << 6) +
                           (char_y_ext << 2) +
                           (char_y_ext << 1);

    assign char_addr = char_pixel_valid
                     ? (row_base + {5'b0, scan_char_x})
                     : 12'd0;

    always @(posedge pclk or posedge reset) begin
        if (reset) begin
            scan_char_x    <= 7'd0;
            scan_glyph_col <= 4'd0;
        end
        else if (!valid) begin
            scan_char_x    <= 7'd0;
            scan_glyph_col <= 4'd0;
        end
        else if (h_addr == 10'd0) begin
            scan_char_x    <= 7'd0;
            scan_glyph_col <= 4'd1;
        end
        else if (scan_glyph_col == 4'd8) begin
            scan_char_x    <= scan_char_x + 7'd1;
            scan_glyph_col <= 4'd0;
        end
        else begin
            scan_glyph_col <= scan_glyph_col + 4'd1;
        end
    end

    reg [3:0] glyph_row_d1;
    reg [3:0] glyph_col_d1;
    reg [6:0] char_x_d1;
    reg [5:0] char_y_d1;
    reg       pixel_valid_d1;
    reg       hsync_d1;
    reg       vsync_d1;

    assign font_addr = {char_ascii, glyph_row_d1};

    reg [3:0] glyph_row_d2;
    reg [3:0] glyph_col_d2;
    reg [6:0] char_x_d2;
    reg [5:0] char_y_d2;
    reg       pixel_valid_d2;
    reg       hsync_d2;
    reg       vsync_d2;

    always @(posedge pclk or posedge reset) begin
        if (reset) begin
            glyph_row_d1  <= 4'd0;
            glyph_col_d1  <= 4'd0;
            char_x_d1     <= 7'd0;
            char_y_d1     <= 6'd0;
            pixel_valid_d1 <= 1'b0;
            hsync_d1      <= 1'b1;
            vsync_d1      <= 1'b1;

            glyph_row_d2  <= 4'd0;
            glyph_col_d2  <= 4'd0;
            char_x_d2     <= 7'd0;
            char_y_d2     <= 6'd0;
            pixel_valid_d2 <= 1'b0;
            hsync_d2      <= 1'b1;
            vsync_d2      <= 1'b1;
        end
        else begin
            glyph_row_d1   <= scan_glyph_row;
            glyph_col_d1   <= scan_glyph_col;
            char_x_d1      <= scan_char_x;
            char_y_d1      <= scan_char_y;
            pixel_valid_d1 <= char_pixel_valid;
            hsync_d1       <= hsync_in;
            vsync_d1       <= vsync_in;

            glyph_row_d2   <= glyph_row_d1;
            glyph_col_d2   <= glyph_col_d1;
            char_x_d2      <= char_x_d1;
            char_y_d2      <= char_y_d1;
            pixel_valid_d2 <= pixel_valid_d1;
            hsync_d2       <= hsync_d1;
            vsync_d2       <= vsync_d1;
        end
    end

    assign hsync = hsync_d2;
    assign vsync = vsync_d2;

    reg [6:0] cursor_x_meta;
    reg [6:0] cursor_x_sync;
    reg [5:0] cursor_y_meta;
    reg [5:0] cursor_y_sync;
    reg       cursor_enable_meta;
    reg       cursor_enable_sync;
    reg       display_enable_meta;
    reg       display_enable_sync;

    always @(posedge pclk or posedge reset) begin
        if (reset) begin
            cursor_x_meta       <= 7'd0;
            cursor_x_sync       <= 7'd0;
            cursor_y_meta       <= 6'd0;
            cursor_y_sync       <= 6'd0;
            cursor_enable_meta  <= 1'b0;
            cursor_enable_sync  <= 1'b0;
            display_enable_meta <= 1'b0;
            display_enable_sync <= 1'b0;
        end
        else begin
            cursor_x_meta       <= cursor_x;
            cursor_x_sync       <= cursor_x_meta;
            cursor_y_meta       <= cursor_y;
            cursor_y_sync       <= cursor_y_meta;
            cursor_enable_meta  <= cursor_enable;
            cursor_enable_sync  <= cursor_enable_meta;
            display_enable_meta <= display_enable;
            display_enable_sync <= display_enable_meta;
        end
    end

    reg       vsync_in_d;
    reg [5:0] blink_frame_cnt;
    reg       cursor_blink_on;

    always @(posedge pclk or posedge reset) begin
        if (reset) begin
            vsync_in_d      <= 1'b1;
            blink_frame_cnt <= 6'd0;
            cursor_blink_on <= 1'b1;
        end
        else begin
            vsync_in_d <= vsync_in;

            if (vsync_in && !vsync_in_d) begin
                if (blink_frame_cnt == 6'd29) begin
                    blink_frame_cnt <= 6'd0;
                    cursor_blink_on <= ~cursor_blink_on;
                end
                else begin
                    blink_frame_cnt <= blink_frame_cnt + 6'd1;
                end
            end
        end
    end


    wire font_pixel = font_data[glyph_col_d2];

    wire cursor_at_char = pixel_valid_d2 &&
                          cursor_enable_sync &&
                          cursor_blink_on &&
                          (char_x_d2 == cursor_x_sync) &&
                          (char_y_d2 == cursor_y_sync);

    // 默认使用字符底部两行的下划线光标。
    wire cursor_pixel = cursor_at_char &&
                        ((glyph_row_d2 == 4'd14) ||
                         (glyph_row_d2 == 4'd15));

    // 若希望改成竖线光标，可将 cursor_pixel 改为：
    // cursor_at_char && (glyph_col_d2 == 4'd0)

    assign vga_data = (display_enable_sync &&
                       pixel_valid_d2 &&
                       (font_pixel || cursor_pixel))
                    ? COLOR_WHITE
                    : COLOR_BLACK;

endmodule

