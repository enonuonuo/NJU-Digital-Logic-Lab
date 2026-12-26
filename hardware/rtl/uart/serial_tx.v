module serial_tx #(
    parameter integer CLK_FREQ  = 50_000_000,
    parameter integer BAUD_RATE = 115200,
    parameter integer CLKS_PER_BIT = (CLK_FREQ + BAUD_RATE / 2) / BAUD_RATE
) (
    input  wire       clk,
    input  wire       rst_n,
    input  wire [7:0] data,
    input  wire       tx_enable,
    output reg        tx_out,
    output wire       tx_ready
);

    reg        busy;
    reg [10:0] tx_frame;
    reg [3:0]  bit_index;
    reg [15:0] baud_count;

    assign tx_ready = ~busy;

    // Frame format: start, 8 data bits (LSB first), odd parity, stop.
    always @(posedge clk or negedge rst_n) begin
        if (!rst_n) begin
            busy       <= 1'b0;
            tx_frame   <= 11'h7ff;
            bit_index  <= 4'd0;
            baud_count <= 16'd0;
            tx_out     <= 1'b1;
        end else if (!busy) begin
            tx_out     <= 1'b1;
            bit_index  <= 4'd0;
            baud_count <= 16'd0;

            if (tx_enable) begin
                tx_frame   <= {1'b1, ~^data, data, 1'b0};
                busy       <= 1'b1;
                tx_out     <= 1'b0;
                bit_index  <= 4'd0;
                baud_count <= 16'd0;
            end
        end else if (baud_count == CLKS_PER_BIT - 1) begin
            baud_count <= 16'd0;

            if (bit_index == 4'd10) begin
                busy      <= 1'b0;
                tx_out    <= 1'b1;
                bit_index <= 4'd0;
            end else begin
                bit_index <= bit_index + 4'd1;
                tx_out    <= tx_frame[bit_index + 4'd1];
            end
        end else begin
            baud_count <= baud_count + 16'd1;
        end
    end

endmodule
