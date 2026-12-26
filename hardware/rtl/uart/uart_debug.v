module uart_debug (
    input  wire        clk,
    input  wire        rst_n,
    input  wire        txd_in,
    output wire        rxd_out,

    output wire [31:0] instaddr,
    output wire [31:0] instdata,
    output wire        iwe,
    output wire [31:0] dataaddr,
    output wire [31:0] mdata,
    output wire        dwe,
    output reg         cpuhalt,
    output wire        cpureset,

    input  wire        stream_enable,
    input  wire        stream_pop,
    output wire [7:0]  stream_data,
    output wire [8:0]  stream_count,
    output reg         stream_overflow,
    output reg         stream_autostart,
    input  wire        stream_tx_write,
    input  wire [7:0]  stream_tx_data,
    output wire        stream_tx_ready
);

    localparam [1:0] STATE_IDLE  = 2'd0;
    localparam [1:0] STATE_LOAD  = 2'd1;
    localparam [1:0] STATE_RESET = 2'd2;

    localparam TARGET_INST = 1'b0;
    localparam TARGET_DATA = 1'b1;

    wire [7:0] rx_data;
    wire       rx_done;
    wire       rx_error;
    reg  [7:0] tx_data;
    reg        tx_enable;
    wire       tx_ready;

    reg [1:0]  state;
    reg        load_target;
    reg        parse_address;
    reg [2:0]  nibble_count;
    reg [31:0] nibble_shift;
    reg [31:0] load_address;
    reg [31:0] write_address;
    reg [31:0] write_data;
    reg        write_pulse;
    reg [4:0]  reset_count;

    // Binary stream mode bypasses the ASCII debugger. A 256-byte FIFO absorbs
    // UART traffic while the CPU writes the received file into DDR2.
    reg [7:0] stream_memory [0:255];
    reg [7:0] stream_read_pointer;
    reg [7:0] stream_write_pointer;
    reg [7:0] stream_data_reg;
    reg [8:0] stream_count_reg;

    wire stream_pop_valid = stream_enable && stream_pop &&
                            (stream_count_reg != 9'd0);
    wire stream_push = stream_enable && rx_done &&
                       (stream_count_reg != 9'd256);

    // The AXI slave samples mem_rdata one cycle after mem_read. Register the
    // popped byte so incrementing the pointer cannot change the returned data.
    assign stream_data  = stream_data_reg;
    assign stream_count = stream_count_reg;
    assign stream_tx_ready = tx_ready;

    function is_hex;
        input [7:0] ch;
        begin
            is_hex = ((ch >= "0") && (ch <= "9")) ||
                     ((ch >= "a") && (ch <= "f")) ||
                     ((ch >= "A") && (ch <= "F"));
        end
    endfunction

    function [3:0] hex_value;
        input [7:0] ch;
        begin
            if ((ch >= "0") && (ch <= "9"))
                hex_value = ch[3:0];
            else if ((ch >= "a") && (ch <= "f"))
                hex_value = ch[3:0] + 4'd9;
            else
                hex_value = ch[3:0] + 4'd9;
        end
    endfunction

    serial_rx #(
        .CLK_FREQ  (50_000_000),
        .BAUD_RATE (115200)
    ) u_serial_rx (
        .clk      (clk),
        .rst_n    (rst_n),
        .txd_in   (txd_in),
        .rx_data  (rx_data),
        .rx_done  (rx_done),
        .rx_error (rx_error)
    );

    serial_tx #(
        .CLK_FREQ  (50_000_000),
        .BAUD_RATE (115200)
    ) u_serial_tx (
        .clk       (clk),
        .rst_n     (rst_n),
        .data      (tx_data),
        .tx_enable (tx_enable),
        .tx_out    (rxd_out),
        .tx_ready  (tx_ready)
    );

    // HEX addresses produced by the Makefile are word addresses. The external
    // memory interfaces use byte addresses, matching the CPU address convention.
    assign instaddr = {14'b0, write_address[15:0], 2'b00};
    assign dataaddr = {15'b0, write_address[14:0], 2'b00};
    assign instdata = write_data;
    assign mdata    = write_data;

    assign iwe = write_pulse && (load_target == TARGET_INST) &&
                 (write_address < 32'd65536);
    assign dwe = write_pulse && (load_target == TARGET_DATA) &&
                 (write_address < 32'd32768);

    assign cpureset = (state == STATE_RESET);

    always @(posedge clk or negedge rst_n) begin
        if (!rst_n) begin
            stream_read_pointer  <= 8'd0;
            stream_write_pointer <= 8'd0;
            stream_data_reg      <= 8'd0;
            stream_count_reg     <= 9'd0;
            stream_overflow      <= 1'b0;
        end else if (!stream_enable) begin
            stream_read_pointer  <= 8'd0;
            stream_write_pointer <= 8'd0;
            stream_data_reg      <= 8'd0;
            stream_count_reg     <= 9'd0;
            stream_overflow      <= 1'b0;
        end else begin
            if (stream_push) begin
                stream_memory[stream_write_pointer] <= rx_data;
                stream_write_pointer <= stream_write_pointer + 8'd1;
            end

            if (stream_pop_valid) begin
                stream_data_reg <= stream_memory[stream_read_pointer];
                stream_read_pointer <= stream_read_pointer + 8'd1;
            end

            case ({stream_push, stream_pop_valid})
                2'b10: stream_count_reg <= stream_count_reg + 9'd1;
                2'b01: stream_count_reg <= stream_count_reg - 9'd1;
                default: stream_count_reg <= stream_count_reg;
            endcase

            if (rx_done && !stream_push)
                stream_overflow <= 1'b1;
        end
    end

    always @(posedge clk or negedge rst_n) begin
        if (!rst_n) begin
            state         <= STATE_IDLE;
            load_target   <= TARGET_INST;
            parse_address <= 1'b0;
            nibble_count  <= 3'd0;
            nibble_shift  <= 32'd0;
            load_address  <= 32'd0;
            write_address <= 32'd0;
            write_data    <= 32'd0;
            write_pulse   <= 1'b0;
            reset_count   <= 5'd0;
            cpuhalt       <= 1'b0;
            tx_data       <= 8'd0;
            tx_enable     <= 1'b0;
            stream_autostart <= 1'b0;
        end else begin
            write_pulse <= 1'b0;
            tx_enable   <= 1'b0;
            stream_autostart <= 1'b0;

            if (!stream_enable && rx_error && tx_ready) begin
                tx_data   <= "E";
                tx_enable <= 1'b1;
            end

            if (stream_enable) begin
                // Binary reception never halts or resets the running CPU.
                state   <= STATE_IDLE;
                cpuhalt <= 1'b0;

                // The firmware uses this path only for loader acknowledgements.
                // ASCII debugger responses are disabled in stream mode, so the
                // existing serial transmitter remains exclusively owned here.
                if (stream_tx_write && tx_ready) begin
                    tx_data   <= stream_tx_data;
                    tx_enable <= 1'b1;
                end
            end else
            case (state)
                STATE_IDLE: begin
                    cpuhalt <= 1'b0;

                    if (rx_done) begin
                        case (rx_data)
                            "i": begin
                                state         <= STATE_LOAD;
                                load_target   <= TARGET_INST;
                                cpuhalt       <= 1'b1;
                                parse_address <= 1'b0;
                                nibble_count  <= 3'd0;
                                nibble_shift  <= 32'd0;
                                load_address  <= 32'd0;

                                if (tx_ready) begin
                                    tx_data   <= "I";
                                    tx_enable <= 1'b1;
                                end
                            end

                            "d": begin
                                state         <= STATE_LOAD;
                                load_target   <= TARGET_DATA;
                                cpuhalt       <= 1'b1;
                                parse_address <= 1'b0;
                                nibble_count  <= 3'd0;
                                nibble_shift  <= 32'd0;
                                load_address  <= 32'd0;

                                if (tx_ready) begin
                                    tx_data   <= "D";
                                    tx_enable <= 1'b1;
                                end
                            end

                            "u": begin
                                // Enter binary stream mode without halting the CPU.
                                // Firmware parses the following command line.
                                stream_autostart <= 1'b1;
                                if (tx_ready) begin
                                    tx_data   <= "U";
                                    tx_enable <= 1'b1;
                                end
                            end

                            "r": begin
                                state       <= STATE_RESET;
                                reset_count <= 5'd0;

                                if (tx_ready) begin
                                    tx_data   <= "R";
                                    tx_enable <= 1'b1;
                                end
                            end

                            "q": begin
                                if (tx_ready) begin
                                    tx_data   <= "Q";
                                    tx_enable <= 1'b1;
                                end
                            end

                            default: begin
                                if (tx_ready) begin
                                    tx_data   <= "?";
                                    tx_enable <= 1'b1;
                                end
                            end
                        endcase
                    end
                end

                STATE_LOAD: begin
                    cpuhalt <= 1'b1;

                    if (rx_done) begin
                        if (rx_data == "q") begin
                            // Finish loading, reset the CPU, then release it.
                            state         <= STATE_RESET;
                            reset_count   <= 5'd0;
                            parse_address <= 1'b0;
                            nibble_count  <= 3'd0;

                            if (tx_ready) begin
                                tx_data   <= "Q";
                                tx_enable <= 1'b1;
                            end
                        end else if (rx_data == "@") begin
                            parse_address <= 1'b1;
                            nibble_count  <= 3'd0;
                            nibble_shift  <= 32'd0;
                        end else if (is_hex(rx_data)) begin
                            nibble_shift <= {nibble_shift[27:0],
                                             hex_value(rx_data)};

                            if (nibble_count == 3'd7) begin
                                nibble_count <= 3'd0;

                                if (parse_address) begin
                                    load_address <= {nibble_shift[27:0],
                                                     hex_value(rx_data)};
                                    parse_address <= 1'b0;
                                end else begin
                                    write_address <= load_address;
                                    write_data    <= {nibble_shift[27:0],
                                                      hex_value(rx_data)};
                                    write_pulse   <= 1'b1;
                                    load_address  <= load_address + 32'd1;
                                end
                            end else begin
                                nibble_count <= nibble_count + 3'd1;
                            end
                        end else if ((rx_data == 8'h0d) ||
                                     (rx_data == 8'h0a) ||
                                     (rx_data == 8'h20) ||
                                     (rx_data == 8'h09)) begin
                            // Whitespace between HEX addresses and words is ignored.
                        end else if (tx_ready) begin
                            tx_data   <= "?";
                            tx_enable <= 1'b1;
                        end
                    end
                end

                STATE_RESET: begin
                    cpuhalt <= 1'b1;

                    if (reset_count == 5'd15) begin
                        state       <= STATE_IDLE;
                        reset_count <= 5'd0;
                        cpuhalt     <= 1'b0;
                    end else begin
                        reset_count <= reset_count + 5'd1;
                    end
                end

                default: begin
                    state   <= STATE_IDLE;
                    cpuhalt <= 1'b0;
                end
            endcase
        end
    end

endmodule
