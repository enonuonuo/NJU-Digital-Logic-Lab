module serial_rx #(
    parameter integer CLK_FREQ  = 50_000_000,
    parameter integer BAUD_RATE = 115200,
    parameter integer CLKS_PER_BIT = (CLK_FREQ + BAUD_RATE / 2) / BAUD_RATE,
    parameter integer HALF_BIT = CLKS_PER_BIT / 2
) (
    input  wire       clk,
    input  wire       rst_n,
    input  wire       txd_in,
    output reg  [7:0] rx_data,
    output reg        rx_done,
    output reg        rx_error
);

    localparam [1:0] STATE_IDLE   = 2'd0;
    localparam [1:0] STATE_START  = 2'd1;
    localparam [1:0] STATE_DATA   = 2'd2;
    localparam [1:0] STATE_PARITY = 2'd3;

    reg [2:0]  rx_sync;
    reg [1:0]  state;
    reg        stop_phase;
    reg [2:0]  bit_index;
    reg [15:0] baud_count;
    reg [7:0]  rx_shift;
    reg        rx_parity;

    // Synchronize the asynchronous USB-UART input before sampling it.
    always @(posedge clk or negedge rst_n) begin
        if (!rst_n) begin
            rx_sync    <= 3'b111;
            state      <= STATE_IDLE;
            stop_phase <= 1'b0;
            bit_index  <= 3'd0;
            baud_count <= 16'd0;
            rx_shift   <= 8'd0;
            rx_parity  <= 1'b0;
            rx_data    <= 8'd0;
            rx_done    <= 1'b0;
            rx_error   <= 1'b0;
        end else begin
            rx_sync  <= {rx_sync[1:0], txd_in};
            rx_done  <= 1'b0;
            rx_error <= 1'b0;

            case (state)
                STATE_IDLE: begin
                    baud_count <= 16'd0;
                    stop_phase <= 1'b0;

                    if (!rx_sync[2]) begin
                        state      <= STATE_START;
                        baud_count <= 16'd0;
                    end
                end

                STATE_START: begin
                    // Confirm the start bit near its midpoint.
                    if (baud_count == HALF_BIT - 1) begin
                        baud_count <= 16'd0;

                        if (!rx_sync[2]) begin
                            state     <= STATE_DATA;
                            bit_index <= 3'd0;
                        end else begin
                            state <= STATE_IDLE;
                        end
                    end else begin
                        baud_count <= baud_count + 16'd1;
                    end
                end

                STATE_DATA: begin
                    if (baud_count == CLKS_PER_BIT - 1) begin
                        baud_count <= 16'd0;

                        if (!stop_phase) begin
                            rx_shift[bit_index] <= rx_sync[2];

                            if (bit_index == 3'd7) begin
                                bit_index  <= 3'd0;
                                stop_phase <= 1'b1;
                            end else begin
                                bit_index <= bit_index + 3'd1;
                            end
                        end else begin
                            rx_parity  <= rx_sync[2];
                            state      <= STATE_PARITY;
                            baud_count <= 16'd0;
                        end
                    end else begin
                        baud_count <= baud_count + 16'd1;
                    end
                end

                STATE_PARITY: begin
                    // Sample the stop bit and validate odd parity.
                    if (baud_count == CLKS_PER_BIT - 1) begin
                        baud_count <= 16'd0;
                        state      <= STATE_IDLE;
                        stop_phase <= 1'b0;

                        if (rx_sync[2] && (rx_parity == ~^rx_shift)) begin
                            rx_data <= rx_shift;
                            rx_done <= 1'b1;
                        end else begin
                            rx_error <= 1'b1;
                        end
                    end else begin
                        baud_count <= baud_count + 16'd1;
                    end
                end

                default: begin
                    state      <= STATE_IDLE;
                    stop_phase <= 1'b0;
                    baud_count <= 16'd0;
                end
            endcase
        end
    end

endmodule
