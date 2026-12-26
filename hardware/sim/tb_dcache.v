`timescale 1ns/1ps

module tb_dcache;
    reg clk = 1'b0;
    reg rst_n = 1'b0;
    reg invalidate = 1'b0;

    reg req = 1'b0;
    reg req_write = 1'b0;
    reg [31:0] req_addr = 32'b0;
    reg [31:0] req_wdata = 32'b0;
    reg [2:0] req_op = 3'b010;
    wire req_ready;
    wire [31:0] req_rdata;
    wire [15:0] hit_count;
    wire [15:0] miss_count;

    wire [31:0] awaddr;
    wire [2:0] awprot;
    wire [2:0] awsize;
    wire awvalid;
    wire awready;
    wire [31:0] wdata;
    wire [3:0] wstrb;
    wire wvalid;
    wire wready;
    wire [1:0] bresp;
    wire bvalid;
    wire bready;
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
    integer write_pulses = 0;

    always #10 clk = ~clk;

    dcache dut (
        .clk(clk), .rst_n(rst_n), .invalidate(invalidate),
        .req(req), .req_write(req_write), .req_addr(req_addr),
        .req_wdata(req_wdata), .req_op(req_op),
        .req_ready(req_ready), .req_rdata(req_rdata),
        .m_axi_awaddr(awaddr), .m_axi_awprot(awprot),
        .m_axi_awsize(awsize), .m_axi_awvalid(awvalid),
        .m_axi_awready(awready), .m_axi_wdata(wdata),
        .m_axi_wstrb(wstrb), .m_axi_wvalid(wvalid),
        .m_axi_wready(wready), .m_axi_bresp(bresp),
        .m_axi_bvalid(bvalid), .m_axi_bready(bready),
        .m_axi_araddr(araddr), .m_axi_arprot(arprot),
        .m_axi_arsize(arsize), .m_axi_arvalid(arvalid),
        .m_axi_arready(arready), .m_axi_rdata(rdata),
        .m_axi_rresp(rresp), .m_axi_rvalid(rvalid),
        .m_axi_rready(rready),
        .hit_count(hit_count), .miss_count(miss_count)
    );

    axi4_lite_slave memory_slave (
        .clk(clk), .rst_n(rst_n),
        .s_axi_awaddr(awaddr), .s_axi_awprot(awprot),
        .s_axi_awsize(awsize), .s_axi_awvalid(awvalid),
        .s_axi_awready(awready), .s_axi_wdata(wdata),
        .s_axi_wstrb(wstrb), .s_axi_wvalid(wvalid),
        .s_axi_wready(wready), .s_axi_bresp(bresp),
        .s_axi_bvalid(bvalid), .s_axi_bready(bready),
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
        if (mem_write) begin
            if (mem_wstrb[0]) memory[mem_addr[13:2]][7:0] <= mem_wdata[7:0];
            if (mem_wstrb[1]) memory[mem_addr[13:2]][15:8] <= mem_wdata[15:8];
            if (mem_wstrb[2]) memory[mem_addr[13:2]][23:16] <= mem_wdata[23:16];
            if (mem_wstrb[3]) memory[mem_addr[13:2]][31:24] <= mem_wdata[31:24];
            write_pulses <= write_pulses + 1;
        end
    end

    task bus_write;
        input [31:0] address;
        input [2:0] operation;
        input [31:0] data;
        begin
            @(negedge clk);
            req = 1'b1;
            req_write = 1'b1;
            req_addr = address;
            req_op = operation;
            req_wdata = data;
            while (!req_ready) @(negedge clk);
            req = 1'b0;
            req_write = 1'b0;
        end
    endtask

    task bus_read;
        input [31:0] address;
        input [2:0] operation;
        output [31:0] data;
        begin
            @(negedge clk);
            req = 1'b1;
            req_write = 1'b0;
            req_addr = address;
            req_op = operation;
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
        memory[32'h040 >> 2] = 32'h11223344;
        memory[32'h044 >> 2] = 32'h80ff7f01;
        memory[32'h048 >> 2] = 32'h33445566;
        memory[32'h04c >> 2] = 32'ha5a55a5a;
        memory[32'h440 >> 2] = 32'hdeadbeef;
        memory[32'h444 >> 2] = 32'h01234567;
        memory[32'h448 >> 2] = 32'h89abcdef;
        memory[32'h44c >> 2] = 32'h55aa33cc;

        repeat (5) @(negedge clk);
        rst_n = 1'b1;

        // A miss refills all four words in the 16-byte line.
        bus_read(32'h00000040, 3'b010, value);
        expect32(value, 32'h11223344, 1);
        expect32(read_pulses, 4, 2);
        expect32({hit_count, miss_count}, {16'd0, 16'd1}, 3);

        // The same word and other lanes then complete without DDR reads.
        bus_read(32'h00000040, 3'b010, value);
        expect32(value, 32'h11223344, 4);
        expect32(read_pulses, 4, 5);
        expect32({hit_count, miss_count}, {16'd1, 16'd1}, 6);
        bus_read(32'h00000045, 3'b000, value);
        expect32(value, 32'h0000007f, 7);
        bus_read(32'h00000046, 3'b000, value);
        expect32(value, 32'hffffffff, 8);
        bus_read(32'h00000047, 3'b000, value);
        expect32(value, 32'hffffff80, 9);
        bus_read(32'h00000046, 3'b101, value);
        expect32(value, 32'h000080ff, 10);
        bus_read(32'h00000046, 3'b001, value);
        expect32(value, 32'hffff80ff, 11);

        // A byte write goes to memory and invalidates the old cached line.
        bus_write(32'h00000041, 3'b000, 32'h000000ee);
        bus_read(32'h00000040, 3'b010, value);
        expect32(value, 32'h1122ee44, 12);
        bus_read(32'h00000041, 3'b000, value);
        expect32(value, 32'hffffffee, 13);
        expect32(read_pulses, 8, 14);
        expect32({hit_count, miss_count}, {16'd7, 16'd2}, 15);

        // 0x440 has the same index as 0x40 but a different tag.
        bus_read(32'h00000440, 3'b010, value);
        expect32(value, 32'hdeadbeef, 16);
        bus_read(32'h00000440, 3'b010, value);
        expect32(value, 32'hdeadbeef, 17);
        bus_read(32'h00000040, 3'b010, value);
        expect32(value, 32'h1122ee44, 18);
        bus_read(32'h00000040, 3'b010, value);
        expect32(value, 32'h1122ee44, 19);
        expect32(read_pulses, 16, 20);
        expect32(write_pulses, 1, 21);
        expect32({hit_count, miss_count}, {16'd9, 16'd4}, 22);

        // A DMA changes DDR behind the cache. Global invalidation must force
        // a refill instead of returning the previously cached word.
        @(negedge clk);
        memory[32'h040 >> 2] = 32'hcafebabe;
        invalidate = 1'b1;
        @(negedge clk);
        invalidate = 1'b0;
        bus_read(32'h00000040, 3'b010, value);
        expect32(value, 32'hcafebabe, 23);
        expect32(read_pulses, 20, 24);
        expect32({hit_count, miss_count}, {16'd9, 16'd5}, 25);

        if (errors == 0)
            $display("PASS: 25 D-Cache refill, hit, write, conflict and invalidate checks");
        else
            $display("FAIL: %0d D-Cache checks", errors);
        $finish;
    end

    initial begin
        #200000;
        $display("FAIL: D-Cache simulation timeout");
        $finish;
    end
endmodule
