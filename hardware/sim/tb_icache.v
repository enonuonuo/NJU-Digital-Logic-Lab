`timescale 1ns/1ps

module tb_icache;
    reg clk = 1'b0;
    reg rst_n = 1'b0;
    reg invalidate = 1'b0;
    reg req = 1'b0;
    reg [31:0] req_addr = 32'b0;
    wire req_ready;
    wire [31:0] req_rdata;
    wire [15:0] hit_count;
    wire [15:0] miss_count;

    wire [31:0] araddr;
    wire [2:0] arprot;
    wire [2:0] arsize;
    wire arvalid;
    wire arready;
    wire [31:0] rdata;
    wire [1:0] rresp;
    wire rvalid;
    wire rready;

    wire mem_read;
    wire mem_write;
    wire [31:0] mem_addr;
    wire [31:0] mem_wdata;
    wire [3:0] mem_wstrb;
    reg [31:0] mem_rdata = 32'b0;

    reg [31:0] memory [0:4095];
    reg [31:0] value;
    integer index;
    integer errors = 0;
    integer read_pulses = 0;

    always #10 clk = ~clk;

    icache dut (
        .clk(clk), .rst_n(rst_n), .invalidate(invalidate),
        .req(req), .req_addr(req_addr),
        .req_ready(req_ready), .req_rdata(req_rdata),
        .m_axi_araddr(araddr), .m_axi_arprot(arprot),
        .m_axi_arsize(arsize), .m_axi_arvalid(arvalid),
        .m_axi_arready(arready), .m_axi_rdata(rdata),
        .m_axi_rresp(rresp), .m_axi_rvalid(rvalid),
        .m_axi_rready(rready),
        .hit_count(hit_count), .miss_count(miss_count)
    );

    axi4_lite_slave memory_slave (
        .clk(clk), .rst_n(rst_n),
        .s_axi_awaddr(32'b0), .s_axi_awprot(3'b0),
        .s_axi_awsize(3'b010), .s_axi_awvalid(1'b0),
        .s_axi_awready(), .s_axi_wdata(32'b0),
        .s_axi_wstrb(4'b0), .s_axi_wvalid(1'b0),
        .s_axi_wready(), .s_axi_bresp(), .s_axi_bvalid(),
        .s_axi_bready(1'b0),
        .s_axi_araddr(araddr), .s_axi_arprot(arprot),
        .s_axi_arsize(arsize), .s_axi_arvalid(arvalid),
        .s_axi_arready(arready), .s_axi_rdata(rdata),
        .s_axi_rresp(rresp), .s_axi_rvalid(rvalid),
        .s_axi_rready(rready), .mem_read(mem_read),
        .mem_write(mem_write), .mem_addr(mem_addr),
        .mem_wdata(mem_wdata), .mem_wstrb(mem_wstrb),
        .mem_rdata(mem_rdata)
    );

    always @(posedge clk) begin
        if (mem_read) begin
            mem_rdata <= memory[mem_addr[13:2]];
            read_pulses <= read_pulses + 1;
        end
    end

    task instruction_read;
        input [31:0] address;
        output [31:0] data;
        begin
            @(negedge clk);
            req = 1'b1;
            req_addr = address;
            while (!req_ready) @(negedge clk);
            data = req_rdata;
            req = 1'b0;
        end
    endtask

    task expect32;
        input [31:0] actual;
        input [31:0] expected;
        input integer test_id;
        begin
            if (actual !== expected) begin
                $display("FAIL test %0d: got %h, expected %h",
                         test_id, actual, expected);
                errors = errors + 1;
            end
        end
    endtask

    initial begin
        for (index = 0; index < 4096; index = index + 1)
            memory[index] = 32'b0;
        memory[32'h040 >> 2] = 32'h00500093;
        memory[32'h044 >> 2] = 32'h00108113;
        memory[32'h048 >> 2] = 32'h00208213;
        memory[32'h04c >> 2] = 32'h00008067;
        memory[32'h440 >> 2] = 32'h02a00093;
        memory[32'h444 >> 2] = 32'h00008067;

        repeat (5) @(negedge clk);
        rst_n = 1'b1;

        instruction_read(32'h00000040, value);
        expect32(value, 32'h00500093, 1);
        expect32(read_pulses, 4, 2);
        expect32({hit_count, miss_count}, {16'd0, 16'd1}, 3);

        instruction_read(32'h00000040, value);
        expect32(value, 32'h00500093, 4);
        instruction_read(32'h00000044, value);
        expect32(value, 32'h00108113, 5);
        instruction_read(32'h00000048, value);
        expect32(value, 32'h00208213, 6);
        expect32(read_pulses, 4, 7);
        expect32({hit_count, miss_count}, {16'd3, 16'd1}, 8);

        // 0x440 conflicts with 0x40 in the direct-mapped cache.
        instruction_read(32'h00000440, value);
        expect32(value, 32'h02a00093, 9);
        instruction_read(32'h00000040, value);
        expect32(value, 32'h00500093, 10);
        expect32(read_pulses, 12, 11);
        expect32({hit_count, miss_count}, {16'd3, 16'd3}, 12);

        // Generated code changes behind the cache; invalidation must reload it.
        @(negedge clk);
        memory[32'h040 >> 2] = 32'h02b00093;
        invalidate = 1'b1;
        @(negedge clk);
        invalidate = 1'b0;
        instruction_read(32'h00000040, value);
        expect32(value, 32'h02b00093, 13);
        expect32(read_pulses, 16, 14);
        expect32({hit_count, miss_count}, {16'd3, 16'd4}, 15);

        if (mem_write !== 1'b0)
            errors = errors + 1;

        if (errors == 0)
            $display("PASS: 15 I-Cache refill, hit, conflict and invalidate checks");
        else
            $display("FAIL: %0d I-Cache checks", errors);
        $finish;
    end

    initial begin
        #200000;
        $display("FAIL: I-Cache simulation timeout");
        $finish;
    end
endmodule
