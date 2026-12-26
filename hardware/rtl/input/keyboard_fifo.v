module keyboard_fifo (
    input  wire        clk,
    input  wire        rst_n,

    input  wire        key_event,
    input  wire [2:0]  key_type,
    input  wire [7:0]  key_ascii,

    // A read of the keyboard data MMIO register asserts pop for one cycle.
    input  wire        pop,
    output reg  [31:0] read_data,

    output reg  [4:0]  count,
    output reg         overflow
);

    // Only 16 entries are required, so registers are preferable to a BRAM IP.
    reg [10:0] events [0:15];
    reg [3:0]  read_ptr;
    reg [3:0]  write_ptr;

    wire pop_accept  = pop && (count != 0);
    wire push_accept = key_event && ((count < 5'd16) || pop_accept);

    always @(posedge clk) begin
        if (!rst_n) begin
            read_ptr  <= 4'd0;
            write_ptr <= 4'd0;
            count     <= 5'd0;
            read_data <= 32'd0;
            overflow  <= 1'b0;
        end else begin
            // Register the popped event. The CPU samples read_data later on
            // the falling edge, after this register has captured the event.
            if (pop) begin
                if (pop_accept) begin
                    read_data <= {21'd0, events[read_ptr]};
                    read_ptr  <= read_ptr + 4'd1;
                end else begin
                    read_data <= 32'd0;
                end
            end

            if (push_accept) begin
                events[write_ptr] <= {key_type, key_ascii};
                write_ptr <= write_ptr + 4'd1;
            end

            case ({push_accept, pop_accept})
                2'b10: count <= count + 5'd1;
                2'b01: count <= count - 5'd1;
                default: count <= count;
            endcase

            if (key_event && !push_accept)
                overflow <= 1'b1;
        end
    end

endmodule
