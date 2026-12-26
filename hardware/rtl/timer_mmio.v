module timer_mmio (
    input  wire        clk,
    input  wire        rst_n,
    output reg  [31:0] milliseconds
);

    // The CPU clock is 50 MHz: 50,000 cycles equal one millisecond.
    reg [15:0] cycle_count;

    always @(posedge clk) begin
        if (!rst_n) begin
            cycle_count <= 16'd0;
            milliseconds <= 32'd0;
        end else if (cycle_count == 16'd49999) begin
            cycle_count <= 16'd0;
            milliseconds <= milliseconds + 32'd1;
        end else begin
            cycle_count <= cycle_count + 16'd1;
        end
    end

endmodule
