`timescale 1ns/1ps

module tb_qspi_spi_master;
    reg clk = 1'b0;
    reg rst_n = 1'b0;
    reg control_write = 1'b0;
    reg data_write = 1'b0;
    reg rate_write = 1'b0;
    reg [31:0] write_data = 32'b0;
    reg [3:0] read_select = 4'h8;
    reg [7:0] miso_shift = 8'h00;
    wire miso = miso_shift[7];
    wire mosi;
    wire sck;
    wire cs_n;
    wire [31:0] read_data;
    reg [7:0] captured_mosi = 8'h00;
    integer failures = 0;

    qspi_spi_master dut (
        .clk(clk),
        .rst_n(rst_n),
        .control_write(control_write),
        .data_write(data_write),
        .rate_write(rate_write),
        .write_data(write_data),
        .read_select(read_select),
        .miso(miso),
        .mosi(mosi),
        .sck(sck),
        .cs_n(cs_n),
        .read_data(read_data)
    );

    always #10 clk = ~clk;

    always @(posedge sck)
        captured_mosi <= {captured_mosi[6:0], mosi};

    always @(negedge sck)
        miso_shift <= {miso_shift[6:0], 1'b0};

    task transfer_and_check;
        input [7:0] tx_value;
        input [7:0] rx_value;
        begin
            @(negedge clk);
            miso_shift = rx_value;
            captured_mosi = 8'h00;
            write_data = {24'b0, tx_value};
            data_write = 1'b1;
            @(negedge clk);
            data_write = 1'b0;
            wait (read_data[0] == 1'b1);
            wait (read_data[0] == 1'b0);
            @(negedge clk);
            read_select = 4'h4;
            @(negedge clk);
            if (read_data[7:0] !== rx_value) begin
                $display("FAIL RX: got %02x expected %02x", read_data[7:0], rx_value);
                failures = failures + 1;
            end
            if (captured_mosi !== tx_value) begin
                $display("FAIL TX: got %02x expected %02x", captured_mosi, tx_value);
                failures = failures + 1;
            end
            read_select = 4'h8;
        end
    endtask

    initial begin
        repeat (4) @(negedge clk);
        rst_n = 1'b1;
        @(negedge clk);
        write_data = 32'h0;
        control_write = 1'b1;
        @(negedge clk);
        control_write = 1'b0;

        transfer_and_check(8'h9f, 8'ha6);
        transfer_and_check(8'h55, 8'h3c);

        if (failures == 0)
            $display("PASS: QSPI SPI mode-0 byte transfers");
        else
            $display("FAIL: %0d QSPI checks", failures);
        $finish;
    end
endmodule
