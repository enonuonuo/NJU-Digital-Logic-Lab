`timescale 1ns/1ps

module tb_generic_dma;
    reg clk = 1'b0;
    reg rst_n = 1'b0;
    always #5 clk = ~clk;

    reg reg_write = 1'b0;
    reg [7:0] reg_addr = 8'b0;
    reg [31:0] reg_wdata = 32'b0;
    wire [31:0] reg_rdata;

    wire [31:0] awaddr;
    wire [7:0] awlen;
    wire [2:0] awsize;
    wire [1:0] awburst;
    wire awvalid;
    reg awready = 1'b1;
    wire [31:0] wdata;
    wire [3:0] wstrb;
    wire wlast;
    wire wvalid;
    reg wready = 1'b1;
    reg [1:0] bresp = 2'b00;
    reg bvalid = 1'b0;
    wire bready;
    wire [31:0] araddr;
    wire [7:0] arlen;
    wire [2:0] arsize;
    wire [1:0] arburst;
    wire arvalid;
    reg arready = 1'b1;
    reg [31:0] rdata = 32'b0;
    reg [1:0] rresp = 2'b00;
    reg rlast = 1'b0;
    reg rvalid = 1'b0;
    wire rready;

    reg [7:0] memory [0:16383];
    reg [31:0] write_address;
    reg [7:0] write_beats_left;
    reg write_active = 1'b0;
    integer failures = 0;
    integer write_beat_count = 0;
    integer read_beat_count = 0;
    integer index;

    generic_dma dut (
        .clk(clk), .rst_n(rst_n),
        .reg_write(reg_write), .reg_addr(reg_addr),
        .reg_wdata(reg_wdata), .reg_rdata(reg_rdata),
        .m_axi_awaddr(awaddr), .m_axi_awlen(awlen),
        .m_axi_awsize(awsize), .m_axi_awburst(awburst),
        .m_axi_awvalid(awvalid), .m_axi_awready(awready),
        .m_axi_wdata(wdata), .m_axi_wstrb(wstrb),
        .m_axi_wlast(wlast), .m_axi_wvalid(wvalid),
        .m_axi_wready(wready), .m_axi_bresp(bresp),
        .m_axi_bvalid(bvalid), .m_axi_bready(bready),
        .m_axi_araddr(araddr), .m_axi_arlen(arlen),
        .m_axi_arsize(arsize), .m_axi_arburst(arburst),
        .m_axi_arvalid(arvalid), .m_axi_arready(arready),
        .m_axi_rdata(rdata), .m_axi_rresp(rresp),
        .m_axi_rlast(rlast), .m_axi_rvalid(rvalid),
        .m_axi_rready(rready)
    );

    // One-outstanding-transaction AXI memory model. Writes accept bursts and
    // check every WLAST/WSTRB/address; reads return one 32-bit little-endian word.
    always @(posedge clk) begin
        bvalid <= 1'b0;
        if (!rst_n) begin
            write_active <= 1'b0;
            rvalid <= 1'b0;
            rlast <= 1'b0;
        end else begin
            if (awvalid && awready) begin
                if (write_active || awsize != 3'b010 || awburst != 2'b01) begin
                    failures = failures + 1;
                    $display("FAIL: invalid or overlapping AW transaction");
                end
                write_address <= awaddr;
                write_beats_left <= awlen + 1'b1;
                write_active <= 1'b1;
            end

            if (wvalid && wready) begin
                if (!write_active) begin
                    failures = failures + 1;
                    $display("FAIL: write data without active address");
                end else begin
                    if (wstrb[0]) memory[write_address] <= wdata[7:0];
                    if (wstrb[1]) memory[write_address + 1] <= wdata[15:8];
                    if (wstrb[2]) memory[write_address + 2] <= wdata[23:16];
                    if (wstrb[3]) memory[write_address + 3] <= wdata[31:24];
                    if (wlast != (write_beats_left == 1)) begin
                        failures = failures + 1;
                        $display("FAIL: WLAST mismatch at %08x", write_address);
                    end
                    if (write_beats_left > 1 && wstrb != 4'b1111) begin
                        failures = failures + 1;
                        $display("FAIL: partial strobe before burst end");
                    end
                    write_address <= write_address + 4;
                    write_beats_left <= write_beats_left - 1'b1;
                    write_beat_count = write_beat_count + 1;
                    if (wlast) begin
                        write_active <= 1'b0;
                        bvalid <= 1'b1;
                    end
                end
            end

            if (rvalid && rready) begin
                rvalid <= 1'b0;
                rlast <= 1'b0;
            end
            if (arvalid && arready) begin
                if (arlen != 0 || arsize != 3'b010 || arburst != 2'b01 ||
                    araddr[1:0] != 0) begin
                    failures = failures + 1;
                    $display("FAIL: invalid read request %08x", araddr);
                end
                rdata <= {memory[araddr + 3], memory[araddr + 2],
                          memory[araddr + 1], memory[araddr]};
                rresp <= 2'b00;
                rlast <= 1'b1;
                rvalid <= 1'b1;
                read_beat_count = read_beat_count + 1;
            end
        end
    end

    task mmio_write;
        input [7:0] address;
        input [31:0] value;
        begin
            @(negedge clk);
            reg_addr = address;
            reg_wdata = value;
            reg_write = 1'b1;
            @(negedge clk);
            reg_write = 1'b0;
        end
    endtask

    task wait_done;
        input integer expected_error;
        integer timeout;
        begin
            timeout = 0;
            reg_addr = 8'h1c;
            @(negedge clk);
            while (reg_rdata[0] && timeout < 20000) begin
                @(negedge clk);
                timeout = timeout + 1;
            end
            // Status: bit 0 busy, bit 1 successful completion, bit 2 error.
            // The ERROR state does not also assert the DONE bit.
            if (reg_rdata[0] || reg_rdata[1] == expected_error[0] ||
                reg_rdata[2] != expected_error[0]) begin
                failures = failures + 1;
                $display("FAIL: completion status %08x timeout=%0d", reg_rdata, timeout);
            end
        end
    endtask

    task check_byte;
        input [31:0] address;
        input [7:0] expected;
        input integer test_number;
        begin
            if (memory[address] !== expected) begin
                failures = failures + 1;
                $display("FAIL test %0d: mem[%08x]=%02x expected=%02x",
                         test_number, address, memory[address], expected);
            end
        end
    endtask

    task configure_common;
        input [1:0] mode;
        input [31:0] source;
        input [31:0] destination;
        input [31:0] length;
        input [31:0] output_length;
        input [31:0] fill_value;
        begin
            mmio_write(8'h04, {30'b0, mode});
            mmio_write(8'h08, source);
            mmio_write(8'h0c, destination);
            mmio_write(8'h10, length);
            mmio_write(8'h14, output_length);
            mmio_write(8'h18, fill_value);
        end
    endtask

    initial begin
        for (index = 0; index < 16384; index = index + 1)
            memory[index] = 8'h5a;

        repeat (5) @(negedge clk);
        rst_n = 1'b1;
        repeat (2) @(negedge clk);

        // Unaligned source, 137 output bytes, several full 16-word bursts and
        // a one-byte final write. The byte after the destination must survive.
        for (index = 0; index < 137; index = index + 1)
            memory[32'h101 + index] = (index * 37 + 11) & 255;
        memory[32'h1000 + 137] = 8'ha6;
        configure_common(2'd0, 32'h101, 32'h1000, 32'd137, 32'd0, 32'd0);
        mmio_write(8'h00, 32'd1);
        wait_done(0);
        for (index = 0; index < 137; index = index + 1)
            check_byte(32'h1000 + index, (index * 37 + 11) & 255, 1);
        check_byte(32'h1000 + 137, 8'ha6, 1);
        reg_addr = 8'h24;
        @(negedge clk);
        if (reg_rdata != 137) begin
            failures = failures + 1;
            $display("FAIL test 1: bytes_read=%0d", reg_rdata);
        end
        reg_addr = 8'h28;
        @(negedge clk);
        if (reg_rdata != 137) begin
            failures = failures + 1;
            $display("FAIL test 1: bytes_written=%0d", reg_rdata);
        end

        // Fill repeats a little-endian 32-bit colour and ends with two bytes.
        memory[32'h1200 + 70] = 8'h7c;
        configure_common(2'd1, 32'b0, 32'h1200, 32'd70, 32'd0, 32'ha1b2c3d4);
        mmio_write(8'h00, 32'd1);
        wait_done(0);
        for (index = 0; index < 70; index = index + 1) begin
            case (index & 3)
                0: check_byte(32'h1200 + index, 8'hd4, 2);
                1: check_byte(32'h1200 + index, 8'hc3, 2);
                2: check_byte(32'h1200 + index, 8'hb2, 2);
                default: check_byte(32'h1200 + index, 8'ha1, 2);
            endcase
        end
        check_byte(32'h1200 + 70, 8'h7c, 2);
        reg_addr = 8'h24;
        @(negedge clk);
        if (reg_rdata != 0) begin
            failures = failures + 1;
            $display("FAIL test 2: fill performed input reads");
        end

        // Unaligned compressed input: literal(128) + repeat(72) = 200 bytes.
        // Literal data cross source words and all three output-buffer flushes.
        memory[32'h0203] = 8'd127;
        for (index = 0; index < 128; index = index + 1)
            memory[32'h0204 + index] = (index * 13 + 7) & 255;
        memory[32'h0284] = 8'd185;
        memory[32'h0285] = 8'he7;
        configure_common(2'd2, 32'h0203, 32'h1400, 32'd131, 32'd200, 32'd0);
        mmio_write(8'h00, 32'd1);
        wait_done(0);
        for (index = 0; index < 128; index = index + 1)
            check_byte(32'h1400 + index, (index * 13 + 7) & 255, 3);
        for (index = 128; index < 200; index = index + 1)
            check_byte(32'h1400 + index, 8'he7, 3);
        reg_addr = 8'h24;
        @(negedge clk);
        if (reg_rdata != 131) begin
            failures = failures + 1;
            $display("FAIL test 3: compressed bytes_read=%0d", reg_rdata);
        end
        reg_addr = 8'h28;
        @(negedge clk);
        if (reg_rdata != 200) begin
            failures = failures + 1;
            $display("FAIL test 3: bytes_written=%0d", reg_rdata);
        end
        reg_addr = 8'h20;
        @(negedge clk);
        if (reg_rdata == 0) begin
            failures = failures + 1;
            $display("FAIL test 3: cycle counter did not run");
        end

        // A run control in byte lane 3 fetches its value from the next word.
        // The read must return to RUN_VALUE, not parse the value as a control.
        memory[32'h0180] = 8'd1;       // two literal bytes
        memory[32'h0181] = 8'h11;
        memory[32'h0182] = 8'h12;
        memory[32'h0183] = 8'hfe;      // run of three, control at lane 3
        memory[32'h0184] = 8'he7;      // value in the following word
        configure_common(2'd2, 32'h0180, 32'h1480, 32'd5, 32'd5, 32'd0);
        mmio_write(8'h00, 32'd1);
        wait_done(0);
        check_byte(32'h1480, 8'h11, 4);
        check_byte(32'h1481, 8'h12, 4);
        check_byte(32'h1482, 8'he7, 4);
        check_byte(32'h1483, 8'he7, 4);
        check_byte(32'h1484, 8'he7, 4);

        // Oversized RLE packet must report an error rather than overflow output.
        memory[32'h0300] = 8'd3;
        memory[32'h0301] = 8'h11;
        memory[32'h0302] = 8'h22;
        memory[32'h0303] = 8'h33;
        memory[32'h0304] = 8'h44;
        configure_common(2'd2, 32'h0300, 32'h1600, 32'd5, 32'd3, 32'd0);
        mmio_write(8'h00, 32'd1);
        wait_done(1);

        // Misaligned destination is rejected before any AXI transaction.
        configure_common(2'd0, 32'h0100, 32'h1701, 32'd4, 32'd0, 32'd0);
        mmio_write(8'h00, 32'd1);
        wait_done(1);

        // Destination register must read back the programmed address.
        reg_addr = 8'h0c;
        @(negedge clk);
        if (reg_rdata != 32'h1701) begin
            failures = failures + 1;
            $display("FAIL test 5: destination readback=%08x", reg_rdata);
        end

        if (failures == 0)
            $display("PASS: all generic DMA copy/fill/RLE and AXI burst checks");
        else
            $display("FAIL: %0d generic DMA checks", failures);
        $display("AXI write beats=%0d read beats=%0d", write_beat_count, read_beat_count);
        $finish;
    end
endmodule
