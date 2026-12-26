`timescale 1ns / 1ps

module vga_ctrl(
    input         pclk,
    input         reset,
    input  [11:0] vga_data,

    output [9:0]  h_addr,
    output [9:0]  v_addr,

    output        hsync,
    output        vsync,

    output        valid,

    output [3:0]  vga_r,
    output [3:0]  vga_g,
    output [3:0]  vga_b
);

// 1024x768@60 Hz, 65 MHz pixel clock.  The historical parameter names
// represent sync end, active start and active end respectively.
parameter h_frontporch = 136;
parameter h_active     = 296;
parameter h_backporch  = 1320;
parameter h_total      = 1344;

parameter v_frontporch = 6;
parameter v_active     = 35;
parameter v_backporch  = 803;
parameter v_total      = 806;

reg [10:0] x_cnt;
reg [9:0] y_cnt;

wire h_valid;
wire v_valid;

always @(posedge reset or posedge pclk) begin
    if (reset == 1'b1)
        x_cnt <= 1;
    else begin
        if (x_cnt == h_total)
            x_cnt <= 1;
        else
            x_cnt <= x_cnt + 11'd1;
    end
end

always @(posedge pclk) begin
    if (reset == 1'b1)
        y_cnt <= 1;
    else begin
        if (y_cnt == v_total & x_cnt == h_total)
            y_cnt <= 1;
        else if (x_cnt == h_total)
            y_cnt <= y_cnt + 10'd1;
    end
end

assign hsync = (x_cnt > h_frontporch);
assign vsync = (y_cnt > v_frontporch);

assign h_valid = (x_cnt > h_active) & (x_cnt <= h_backporch);
assign v_valid = (y_cnt > v_active) & (y_cnt <= v_backporch);
assign valid   = h_valid & v_valid;

assign h_addr = h_valid ? (x_cnt - 11'd297) : {10{1'b0}};
assign v_addr = v_valid ? (y_cnt - 10'd36)  : {10{1'b0}};

assign vga_r = vga_data[11:8];
assign vga_g = vga_data[7:4];
assign vga_b = vga_data[3:0];

endmodule