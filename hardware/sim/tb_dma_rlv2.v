`timescale 1ns/1ps

module tb_dma_rlv2;
    reg clk = 1'b0;
    reg rst_n = 1'b0;
    always #5 clk = ~clk;

    reg reg_write = 1'b0;
    reg [7:0] reg_addr = 0;
    reg [31:0] reg_wdata = 0;
    wire [31:0] reg_rdata;
    wire [31:0] awaddr;
    wire [7:0] awlen;
    wire [2:0] awsize;
    wire [1:0] awburst;
    wire awvalid;
    wire awready = 1'b1;
    wire [31:0] wdata;
    wire [3:0] wstrb;
    wire wlast;
    wire wvalid;
    wire wready = 1'b1;
    wire [1:0] bresp = 2'b00;
    reg bvalid = 1'b0;
    wire bready;
    wire [31:0] araddr;
    wire [7:0] arlen;
    wire [2:0] arsize;
    wire [1:0] arburst;
    wire arvalid;
    wire arready = 1'b1;
    reg [31:0] rdata = 0;
    wire [1:0] rresp = 2'b00;
    reg rlast = 1'b0;
    reg rvalid = 1'b0;
    wire rready;

    // Source at 0x100 and destination at 0x40000; reserve a full 1K frame.
    reg [7:0] memory [0:1179647];
    reg [7:0] expected [0:786431];
    reg [31:0] write_address;
    reg [7:0] write_beats_left;
    reg write_active = 1'b0;
    integer index;
    integer errors = 0;
    integer timeout;
    `include "rlv2_config.vh"

    generic_dma dut (
        .clk(clk), .rst_n(rst_n), .reg_write(reg_write),
        .reg_addr(reg_addr), .reg_wdata(reg_wdata), .reg_rdata(reg_rdata),
        .m_axi_awaddr(awaddr), .m_axi_awlen(awlen), .m_axi_awsize(awsize),
        .m_axi_awburst(awburst), .m_axi_awvalid(awvalid),
        .m_axi_awready(awready), .m_axi_wdata(wdata), .m_axi_wstrb(wstrb),
        .m_axi_wlast(wlast), .m_axi_wvalid(wvalid), .m_axi_wready(wready),
        .m_axi_bresp(bresp), .m_axi_bvalid(bvalid), .m_axi_bready(bready),
        .m_axi_araddr(araddr), .m_axi_arlen(arlen), .m_axi_arsize(arsize),
        .m_axi_arburst(arburst), .m_axi_arvalid(arvalid),
        .m_axi_arready(arready), .m_axi_rdata(rdata), .m_axi_rresp(rresp),
        .m_axi_rlast(rlast), .m_axi_rvalid(rvalid), .m_axi_rready(rready)
    );

    always @(posedge clk) begin
        bvalid <= 1'b0;
        if (awvalid && awready) begin
            write_address <= awaddr;
            write_beats_left <= awlen + 1'b1;
            write_active <= 1'b1;
        end
        if (wvalid && wready) begin
            if (!write_active || (wlast != (write_beats_left == 1))) begin
                errors = errors + 1;
                $display("FAIL: AXI burst sequencing at %08x", write_address);
            end
            if (wstrb[0]) memory[write_address] <= wdata[7:0];
            if (wstrb[1]) memory[write_address + 1] <= wdata[15:8];
            if (wstrb[2]) memory[write_address + 2] <= wdata[23:16];
            if (wstrb[3]) memory[write_address + 3] <= wdata[31:24];
            write_address <= write_address + 4;
            write_beats_left <= write_beats_left - 1'b1;
            if (wlast) begin
                write_active <= 1'b0;
                bvalid <= 1'b1;
            end
        end
        if (rvalid && rready) begin
            rvalid <= 1'b0;
            rlast <= 1'b0;
        end
        if (arvalid && arready) begin
            rdata <= {memory[araddr + 3], memory[araddr + 2],
                      memory[araddr + 1], memory[araddr]};
            rlast <= 1'b1;
            rvalid <= 1'b1;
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

    initial begin
        for (index = 0; index < 1179648; index = index + 1)
            memory[index] = 0;
        $readmemh("rlv2_input.hex", memory);
        $readmemh("rlv2_expected.hex", expected);
        repeat (5) @(negedge clk);
        rst_n = 1'b1;
        mmio_write(8'h04, 32'd2);
        mmio_write(8'h08, 32'h00000100);
        mmio_write(8'h0c, 32'h00040000);
        mmio_write(8'h10, RLV2_COMPRESSED_SIZE);
        mmio_write(8'h14, RLV2_FRAME_SIZE);
        mmio_write(8'h18, 0);
        mmio_write(8'h00, 1);

        reg_addr = 8'h1c;
        timeout = 0;
        @(negedge clk);
        while (reg_rdata[0] && timeout < 2100000) begin
            @(negedge clk);
            timeout = timeout + 1;
        end
        if (reg_rdata != 2) begin
            errors = errors + 1;
            $display("FAIL: RLV2 DMA status=%08x timeout=%0d", reg_rdata, timeout);
        end
        for (index = 0; index < RLV2_FRAME_SIZE; index = index + 1) begin
            if (memory[32'h40000 + index] !== expected[index]) begin
                if (errors < 10)
                    $display("FAIL: pixel %0d got=%02x expected=%02x", index,
                             memory[32'h40000 + index], expected[index]);
                errors = errors + 1;
            end
        end
        reg_addr = 8'h20;
        @(negedge clk);
        $display("RLV2 first frame: %0d compressed bytes, %0d output bytes, %0d cycles",
                 RLV2_COMPRESSED_SIZE, RLV2_FRAME_SIZE, reg_rdata);
        if (reg_rdata >= 2083334) begin
            errors = errors + 1;
            $display("FAIL: frame exceeds ideal 50 MHz 24 fps cycle budget");
        end else begin
            $display("Ideal DMA-only rate budget: PASS (%0d cycles < 2083334)", reg_rdata);
        end
        if (errors == 0)
            $display("PASS: full RLV2 color frame matches reference decode");
        else
            $display("FAIL: %0d full-frame checks", errors);
        $finish;
    end
endmodule
