`timescale 1ns/1ps

module tb_uart_debug;

    localparam integer CLKS_PER_BIT = 434;

    reg clk = 1'b0;
    reg rst_n = 1'b0;
    reg txd_in = 1'b1;
    wire rxd_out;

    wire [31:0] instaddr;
    wire [31:0] instdata;
    wire iwe;
    wire [31:0] dataaddr;
    wire [31:0] mdata;
    wire dwe;
    wire cpuhalt;
    wire cpureset;

    reg stream_enable;
    reg stream_pop = 1'b0;
    wire [7:0] stream_data;
    wire [8:0] stream_count;
    wire stream_overflow;
    wire stream_autostart;

    wire [7:0] monitor_data;
    wire monitor_done;
    wire monitor_error;

    integer error_count = 0;
    integer inst_write_count = 0;
    integer data_write_count = 0;
    integer ack_count = 0;
    integer reset_pulse_count = 0;
    integer autostart_pulse_count = 0;
    integer resets_before_u = 0;
    reg [31:0] inst_addresses [0:1];
    reg [31:0] inst_words [0:1];
    reg [31:0] data_write_address;
    reg [31:0] data_write_word;
    reg [7:0] acknowledgements [0:5];

    always #10 clk = ~clk;

    uart_debug dut (
        .clk(clk),
        .rst_n(rst_n),
        .txd_in(txd_in),
        .rxd_out(rxd_out),
        .instaddr(instaddr),
        .instdata(instdata),
        .iwe(iwe),
        .dataaddr(dataaddr),
        .mdata(mdata),
        .dwe(dwe),
        .cpuhalt(cpuhalt),
        .cpureset(cpureset),
        .stream_enable(stream_enable),
        .stream_pop(stream_pop),
        .stream_data(stream_data),
        .stream_count(stream_count),
        .stream_overflow(stream_overflow),
        .stream_autostart(stream_autostart)
    );

    serial_rx #(
        .CLK_FREQ(50_000_000),
        .BAUD_RATE(115200)
    ) monitor_rx (
        .clk(clk),
        .rst_n(rst_n),
        .txd_in(rxd_out),
        .rx_data(monitor_data),
        .rx_done(monitor_done),
        .rx_error(monitor_error)
    );

    // Mirror system_top: autostart enables binary streaming without a reset.
    always @(posedge clk or negedge rst_n) begin
        if (!rst_n)
            stream_enable <= 1'b0;
        else if (stream_autostart)
            stream_enable <= 1'b1;
    end

    always @(posedge clk) begin
        if (stream_autostart)
            autostart_pulse_count <= autostart_pulse_count + 1;

        if (iwe) begin
            if (inst_write_count < 2) begin
                inst_addresses[inst_write_count] <= instaddr;
                inst_words[inst_write_count] <= instdata;
            end
            inst_write_count <= inst_write_count + 1;
        end

        if (dwe) begin
            data_write_address <= dataaddr;
            data_write_word <= mdata;
            data_write_count <= data_write_count + 1;
        end

        if (monitor_done) begin
            if (ack_count < 6)
                acknowledgements[ack_count] <= monitor_data;
            ack_count <= ack_count + 1;
        end

        if (monitor_error) begin
            $display("Monitor UART framing/parity error");
            error_count <= error_count + 1;
        end

        if (cpureset)
            reset_pulse_count <= reset_pulse_count + 1;
    end

    task send_byte;
        input [7:0] value;
        integer bit_index;
        begin
            txd_in = 1'b0;
            repeat (CLKS_PER_BIT) @(posedge clk);

            for (bit_index = 0; bit_index < 8; bit_index = bit_index + 1) begin
                txd_in = value[bit_index];
                repeat (CLKS_PER_BIT) @(posedge clk);
            end

            txd_in = ~^value;
            repeat (CLKS_PER_BIT) @(posedge clk);
            txd_in = 1'b1;
            repeat (CLKS_PER_BIT) @(posedge clk);
        end
    endtask

    task send_hex_digit;
        input [3:0] value;
        begin
            if (value < 10)
                send_byte("0" + value);
            else
                send_byte("A" + value - 10);
        end
    endtask

    task send_hex_word;
        input [31:0] value;
        integer digit_index;
        begin
            for (digit_index = 7; digit_index >= 0; digit_index = digit_index - 1)
                send_hex_digit(value[digit_index * 4 +: 4]);
        end
    endtask

    initial begin
        repeat (10) @(posedge clk);
        rst_n = 1'b1;
        repeat (10) @(posedge clk);

        // Load two instruction words starting at word address 2.
        send_byte("i");
        send_byte("@");
        send_hex_word(32'h00000002);
        send_byte(8'h0a);
        send_hex_word(32'h12345678);
        send_byte(8'h0a);
        send_hex_word(32'hdeadbeef);
        send_byte(8'h0a);
        send_byte("q");
        repeat (100) @(posedge clk);

        // Load one data word at word address 3.
        send_byte("d");
        send_byte("@");
        send_hex_word(32'h00000003);
        send_byte(8'h0a);
        send_hex_word(32'ha5a5a5a5);
        send_byte(8'h0a);
        send_byte("q");
        repeat (100) @(posedge clk);

        // Explicit CPU reset command.
        send_byte("r");
        repeat (10000) @(posedge clk);

        // Automatic upload mode must acknowledge U and preserve the running CPU.
        resets_before_u = reset_pulse_count;
        send_byte("u");
        repeat (10000) @(posedge clk);

        if (inst_write_count != 2) begin
            $display("FAIL: instruction write count = %0d", inst_write_count);
            error_count = error_count + 1;
        end
        if ((inst_addresses[0] !== 32'h00000008) ||
            (inst_addresses[1] !== 32'h0000000c)) begin
            $display("FAIL: instruction addresses = %h %h",
                     inst_addresses[0], inst_addresses[1]);
            error_count = error_count + 1;
        end
        if ((inst_words[0] !== 32'h12345678) ||
            (inst_words[1] !== 32'hdeadbeef)) begin
            $display("FAIL: instruction words = %h %h",
                     inst_words[0], inst_words[1]);
            error_count = error_count + 1;
        end
        if ((data_write_count != 1) ||
            (data_write_address !== 32'h0000000c) ||
            (data_write_word !== 32'ha5a5a5a5)) begin
            $display("FAIL: data write count/address/word = %0d %h %h",
                     data_write_count, data_write_address, data_write_word);
            error_count = error_count + 1;
        end
        if (ack_count != 6) begin
            $display("FAIL: ACK count = %0d", ack_count);
            error_count = error_count + 1;
        end else if ((acknowledgements[0] != "I") ||
                     (acknowledgements[1] != "Q") ||
                     (acknowledgements[2] != "D") ||
                     (acknowledgements[3] != "Q") ||
                     (acknowledgements[4] != "R") ||
                     (acknowledgements[5] != "U")) begin
            $display("FAIL: ACK sequence = %c %c %c %c %c %c",
                     acknowledgements[0], acknowledgements[1],
                     acknowledgements[2], acknowledgements[3],
                     acknowledgements[4], acknowledgements[5]);
            error_count = error_count + 1;
        end
        if (autostart_pulse_count != 1 || !stream_enable) begin
            $display("FAIL: autostart pulses=%0d stream_enable=%b",
                     autostart_pulse_count, stream_enable);
            error_count = error_count + 1;
        end
        if (reset_pulse_count != resets_before_u) begin
            $display("FAIL: upload command caused CPU reset pulses");
            error_count = error_count + 1;
        end
        if (reset_pulse_count < 40) begin
            $display("FAIL: reset pulses too short = %0d", reset_pulse_count);
            error_count = error_count + 1;
        end
        if (cpuhalt || cpureset) begin
            $display("FAIL: CPU did not leave reset state");
            error_count = error_count + 1;
        end

        if (error_count == 0)
            $display("PASS: UART HEX loading, reset and no-reset upload handshake verified");
        else
            $display("FAIL: %0d test errors", error_count);

        $finish;
    end

    initial begin
        #20000000;
        $display("FAIL: simulation timeout");
        $finish;
    end

endmodule
